// Peer wire protocol.
#include "internal.h"

/* ---------------- peer wire (many peers, one poll loop) ---------------- */

void tr_conn_kill(conn_t *c, int kind, const char *fmt, ...) {
    if (c->dead)
        return;
    c->dead = 1;
    c->kind = kind;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(c->why, sizeof c->why, fmt, ap);
    va_end(ap);
}
void tr_wq_raw(conn_t *c, const void *d, size_t n) {
    if (c->dead)
        return;
    if (c->wlen + n > c->wcap) {
        size_t nc = c->wcap ? c->wcap : 4096;
        while (nc < c->wlen + n)
            nc *= 2;
        if (nc > (size_t)2 * 1024 * 1024) {
            tr_conn_kill(c, K_FAIL, "send buffer overflow");
            return;
        }
        uint8_t *nb = realloc(c->wbuf, nc);
        if (!nb) {
            tr_conn_kill(c, K_FAIL, "out of memory");
            return;
        }
        c->wbuf = nb;
        c->wcap = nc;
    }
    memcpy(c->wbuf + c->wlen, d, n);
    c->wlen += n;
}
// Queues bytes for sending, encrypting them in order once the connection negotiated RC4.
void tr_wq(conn_t *c, const void *d, size_t n) {
    if (!c->tx_on) {
        tr_wq_raw(c, d, n);
        return;
    }
    size_t before = c->wlen;
    tr_wq_raw(c, d, n);
    if (!c->dead && c->wlen == before + n)
        tr_rc4_crypt(&c->tx, c->wbuf + before, n);
}
void tr_msg(conn_t *c, uint8_t id, const void *payload, uint32_t n) {
    uint8_t h[5];
    put32(h, n + 1);
    h[4] = id;
    tr_wq(c, h, 5);
    if (n)
        tr_wq(c, payload, n);
}
void tr_msg3(conn_t *c, uint8_t id, int cnt, uint32_t a, uint32_t b, uint32_t d) {
    uint8_t p[12];
    put32(p, a);
    put32(p + 4, b);
    put32(p + 8, d);
    tr_msg(c, id, p, cnt * 4);
}
void tr_conn_flush(conn_t *c, int64_t now) {
    while (c->wlen && !c->dead) {
        ssize_t k = tr_sock_send(c->fd, c->wbuf, c->wlen);
        if (k > 0) {
            memmove(c->wbuf, c->wbuf + k, c->wlen - k);
            c->wlen -= k;
            // Do not end ratio-based seeding with unsent blocks in the write queue.
            if (!c->wlen) {
                c->sent += c->pending_upload;
                g_up_bytes += c->pending_upload;
                c->pending_upload = 0;
            }
            c->last_send = now;
            continue;
        }
        if (k < 0 && (errno == EAGAIN || errno == EINTR))
            break;
        int e = k < 0 ? errno : EPIPE;
        tr_conn_kill(c, K_FAIL, "send: " EFMT, EARG(e));
    }
}

static void bf_merge(torrent_t *t, conn_t *c, const uint8_t *src) {
    for (uint32_t i = 0; i < t->npieces; i++)
        if (bit(src, i) && !bit(c->bf, i)) {
            c->bf[i >> 3] |= 0x80 >> (i & 7);
            avail[i]++;
            c->npeer++;
            if (!t->have[i])
                c->wanted++;
        }
    c->pick_retry = 0;
}
static void handle_ext(torrent_t *t, conn_t *c, const uint8_t *m, uint32_t n) {
    if (n < 2)
        return;
    const uint8_t *p = m + 2;
    B *d = tr_bparse(&p, m + n, 0);
    if (!d || d->t != 'd') {
        tr_bfree(d);
        return;
    }
    if (m[1] == 0) {
        B *mm = tr_bget(d, "m"), *px = tr_bget(mm, "ut_pex"), *rq = tr_bget(d, "reqq"), *v = tr_bget(d, "v");
        if (px && px->t == 'i' && px->i > 0 && px->i < 256)
            c->ut_pex = (int)px->i;
        if (rq && rq->t == 'i' && rq->i > 0)
            c->reqq = rq->i > 250 ? 250 : (int)rq->i;
        if (v && v->t == 's')
            PLOG("Peer %s: client %.*s", c->addr, (int)(v->n > 40 ? 40 : v->n), v->s);
    } else if (m[1] == 1 && !g_private) {
        B *ad = tr_bget(d, "added");
        if (ad && ad->t == 's') {
            size_t lim = ad->n > 300 ? 300 : ad->n;
            unsigned k = tr_add_compact(ad->s, lim - lim % 6, SRC_PEX);
            if (k)
                PLOG("Peer %s: PEX gave %u new peers", c->addr, k);
        }
    }
    tr_bfree(d);
    (void)t;
}
static void handle_msg(torrent_t *t, conn_t *c, const uint8_t *m, uint32_t n, int64_t now) {
    switch (m[0]) {
    case 0:
        if (!c->peer_choking) {
            c->peer_choking = 1;
            c->since_choked = now;
            while (c->nrq)
                tr_req_drop(c, c->nrq - 1, 0);
        }
        break;
    case 1:
        if (c->peer_choking) {
            c->peer_choking = 0;
            c->pick_retry = 0;
            PLOG("Peer %s unchoked us after %ds", c->addr, (int)((now - c->t_open) / 1000));
        }
        break;
    case 2:
        c->peer_interested = 1;
        break;
    case 3:
        c->peer_interested = 0;
        c->nup = 0;
        break;
    case 4:
        if (n >= 5) {
            uint32_t i = be32(m + 1);
            if (i < t->npieces && !bit(c->bf, i)) {
                c->bf[i >> 3] |= 0x80 >> (i & 7);
                avail[i]++;
                c->npeer++;
                if (!t->have[i]) {
                    c->wanted++;
                    c->pick_retry = 0;
                }
            }
        }
        break;
    case 5:
        if (n - 1 < (t->npieces + 7) / 8) {
            tr_conn_kill(c, K_FAIL, "bad bitfield length");
            break;
        }
        bf_merge(t, c, m + 1);
        break;
    case 0x0E: {
        size_t bl = (t->npieces + 7) / 8;
        uint8_t *all = malloc(bl);
        if (all) {
            memset(all, 0xFF, bl);
            bf_merge(t, c, all);
            free(all);
        }
    } break;
    case 0x0F:
        break;
    case 6:
        if (n >= 13 && opts.upload && !c->am_choking && c->nup < MAX_UPQ) {
            uint32_t i = be32(m + 1), o = be32(m + 5), l = be32(m + 9);
            if (i < t->npieces && t->have[i] && l && l <= 32768 && o <= tr_piece_len(t, i) &&
                l <= tr_piece_len(t, i) - o) {
                preq_t *r = &c->up[c->nup++];
                r->piece = i;
                r->off = o;
                r->len = l;
                r->sent = now;
            }
        }
        break;
    case 8:
        if (n >= 13) {
            uint32_t i = be32(m + 1), o = be32(m + 5);
            for (int k = 0; k < c->nup; k++)
                if (c->up[k].piece == i && c->up[k].off == o) {
                    memmove(&c->up[k], &c->up[k + 1], (size_t)(c->nup - k - 1) * sizeof c->up[0]);
                    c->nup--;
                    break;
                }
        }
        break;
    case 0x10:
        if (n >= 13) {
            uint32_t i = be32(m + 1), o = be32(m + 5);
            for (int k = 0; k < c->nrq; k++)
                if (c->rq[k].piece == i && c->rq[k].off == o) {
                    tr_req_drop(c, k, 0);
                    break;
                }
            c->pick_retry = now + 2000;
        }
        break;
    case 7: {
        if (n < 9)
            break;
        uint32_t idx = be32(m + 1), off = be32(m + 5), len = n - 9;
        for (int k = 0; k < c->nrq; k++)
            if (c->rq[k].piece == idx && c->rq[k].off == off) {
                tr_req_drop(c, k, 0);
                break;
            }
        int a = idx < t->npieces ? tr_act_find(idx) : -1;
        if (a < 0 || off % BLOCK)
            break;
        active_t *p = &act[a];
        uint32_t b = off / BLOCK;
        if (b >= p->nblocks || len != blen(p, b) || p->got[b])
            break;
        memcpy(p->buf + off, m + 9, len);
        p->got[b] = 1;
        p->ngot++;
        p->from[b] = c->cand;
        if (!c->got) {
            pthread_mutex_lock(&st_lock);
            if (c->cand >= 0 && (size_t)c->cand < ncands) {
                cands[c->cand].worked = 1;
                cands[c->cand].fails = 0;
                cands[c->cand].seen = (uint32_t)time(NULL);
            }
            pthread_mutex_unlock(&st_lock);
        }
        if (!stats.blocks)
            LOG("First payload block: peer %s, piece=%u offset=%u bytes=%u after %lldms", c->addr, idx, off, len,
                (long long)(now - log_t0));
        if (!c->got)
            PLOG("Peer %s: first block after %ds", c->addr, (int)((now - c->t_open) / 1000));
        c->got += len;
        c->last_block = now;
        g_last_block = now;
        c->snubbed = 0;
        stats.blocks++;
        stats.payload_bytes += len;
        if (p->rq[b])
            for (int k = 0; k < MAX_CONN; k++) {
                conn_t *o = &conns[k];
                if (o == c || o->state != PS_ACTIVE)
                    continue;
                for (int i = 0; i < o->nrq; i++)
                    if (o->rq[i].piece == idx && o->rq[i].off == off) {
                        tr_req_drop(o, i, 1);
                        break;
                    }
            }
        if (p->ngot == p->nblocks)
            tr_piece_done(t, a, now);
        break;
    }
    case 20:
        handle_ext(t, c, m, n);
        break;
    default:
        break;
    }
    if (!c->dead && c->wanted && !c->am_interested) {
        c->am_interested = 1;
        tr_msg(c, 2, NULL, 0);
        if (c->peer_choking)
            c->since_choked = now;
    }
}
void tr_build_handshake(uint8_t hs[68]) {
    memset(hs, 0, 68);
    hs[0] = 19;
    memcpy(hs + 1, "BitTorrent protocol", 19);
    hs[25] = 0x10;
    memcpy(hs + 28, g_t->ihash, 20);
    memcpy(hs + 48, peer_id, 20);
}
void tr_send_handshake(conn_t *c) {
    uint8_t hs[68];
    tr_build_handshake(hs);
    tr_wq(c, hs, 68);
}
// Opens an outgoing conversation: plaintext, or message stream encryption for peers that need it.
void tr_conn_begin_handshake(conn_t *c) {
    if (c->use_mse && !tr_mse_begin(c)) {
        c->encrypted_session = 1;
        return;
    }
    tr_send_handshake(c);
}
static void conn_handshake(torrent_t *t, conn_t *c, int64_t now) {
    const uint8_t *h = c->rbuf;
    if (h[0] != 19 || memcmp(h + 1, "BitTorrent protocol", 19)) {
        stats.hs_fail++;
        tr_conn_kill(c, K_FAIL, "not a plain BitTorrent handshake (encrypted peer?)");
        return;
    }
    if (memcmp(h + 28, t->ihash, 20)) {
        stats.hs_fail++;
        tr_conn_kill(c, K_FAIL, "peer is serving a different torrent");
        return;
    }
    if (!memcmp(h + 48, peer_id, 20)) {
        stats.self++;
        tr_conn_kill(c, K_BAN, "connected to ourselves");
        return;
    }
    for (int k = 0; k < MAX_CONN; k++) {
        conn_t *o = &conns[k];
        if (o != c && o->state == PS_ACTIVE && !o->dead && !memcmp(o->pid, h + 48, 20)) {
            tr_conn_kill(c, K_IDLE, "duplicate connection");
            return;
        }
    }
    memcpy(c->pid, h + 48, 20);
    if (c->use_mse && c->cand >= 0) {
        pthread_mutex_lock(&st_lock);
        if ((size_t)c->cand < ncands)
            cands[c->cand].mse = 3; // this peer works with encryption; keep using it
        pthread_mutex_unlock(&st_lock);
    }
    c->ext = (h[25] & 0x10) != 0;
    c->bf = calloc((t->npieces + 7) / 8, 1);
    c->unserved = calloc((t->npieces + 7) / 8, 1);
    if (!c->bf || !c->unserved) {
        tr_conn_kill(c, K_FAIL, "out of memory");
        return;
    }
    c->state = PS_ACTIVE;
    c->peer_choking = 1;
    c->am_choking = 1;
    c->reqq = 64;
    c->since_choked = now;
    c->last_interest = now;
    c->last_recv = now;
    stats.handshakes++;
    if (c->incoming)
        tr_send_handshake(c);
    if (c->ext) {
        char e[128];
        unsigned lp;
        pthread_mutex_lock(&st_lock);
        lp = listen_port;
        pthread_mutex_unlock(&st_lock);
        int el = g_private ? snprintf(e, sizeof e, "d1:mde1:pi%ue4:reqqi250e1:v12:NULL_store 1e", lp)
                           : snprintf(e, sizeof e, "d1:md6:ut_pexi1ee1:pi%ue4:reqqi250e1:v12:NULL_store 1e", lp);
        uint8_t hdr[6];
        put32(hdr, (uint32_t)el + 2);
        hdr[4] = 20;
        hdr[5] = 0;
        tr_wq(c, hdr, 6);
        tr_wq(c, e, el);
    }
    if (g_nhave) {
        size_t bl = (t->npieces + 7) / 8;
        uint8_t *bf = calloc(bl, 1);
        if (bf) {
            for (uint32_t i = 0; i < t->npieces; i++)
                if (t->have[i])
                    bf[i >> 3] |= 0x80 >> (i & 7);
            tr_msg(c, 5, bf, (uint32_t)bl);
            free(bf);
        }
    }
    if (stats.handshakes <= 3)
        LOG("Peer %s: handshake ok after %dms%s%s", c->addr, (int)(now - c->t_open), c->ext ? ", extensions" : "",
            c->incoming ? ", incoming" : "");
    else
        PLOG("Peer %s: handshake ok after %dms%s%s", c->addr, (int)(now - c->t_open), c->ext ? ", extensions" : "",
             c->incoming ? ", incoming" : "");
}
// Whether the bytes received so far can still be a plain handshake. An encrypted one starts with a random key, whose
// first byte can also be 19, so the whole protocol name counts.
static int plain_handshake(const conn_t *c) {
    static const char name[] = "\x13" "BitTorrent protocol";
    size_t n = c->rlen < sizeof name - 1 ? c->rlen : sizeof name - 1;
    return !memcmp(c->rbuf, name, n);
}
static void conn_process(torrent_t *t, conn_t *c, int64_t now) {
    size_t o = 0;
    if (c->state == PS_HANDSHAKE) {
        if (!c->mse && !c->encrypted_session && c->incoming && !plain_handshake(c)) {
            if (opts.encryption == 3) {
                tr_conn_kill(c, K_FAIL, "encrypted connections are turned off");
                return;
            }
            c->encrypted_session = 1; // an incoming peer that opens with a key exchange instead of the plain handshake
            if (tr_mse_accept(c)) {
                tr_conn_kill(c, K_FAIL, "out of memory");
                return;
            }
        }
        if (c->mse) {
            int r = tr_mse_step(c);
            if (c->dead || r <= 0)
                return;
        }
        if (c->rlen < 68) {
            if (!plain_handshake(c)) {
                stats.hs_fail++;
                if (!c->incoming && !c->use_mse)
                    c->mse_hint = 1;
                tr_conn_kill(c, K_FAIL, "not a plain BitTorrent handshake (encrypted peer?)");
            }
            return;
        }
        if (c->incoming && opts.encryption == 2 && !c->encrypted_session) {
            tr_conn_kill(c, K_FAIL, "plain connections are turned off");
            return;
        }
        conn_handshake(t, c, now);
        o = 68;
    }
    while (!c->dead && !g_halt && c->state == PS_ACTIVE && c->rlen - o >= 4) {
        uint32_t L = be32(c->rbuf + o);
        if (L > g_maxmsg) {
            tr_conn_kill(c, K_FAIL, "oversized message (%u bytes)", L);
            break;
        }
        if (c->rlen - o < 4 + (size_t)L)
            break;
        if (L)
            handle_msg(t, c, c->rbuf + o + 4, L, now);
        o += 4 + (size_t)L;
    }
    if (o) {
        memmove(c->rbuf, c->rbuf + o, c->rlen - o);
        c->rlen -= o;
    }
    if (c->rlen >= 4 && c->state == PS_ACTIVE) {
        size_t need = 4 + (size_t)be32(c->rbuf);
        if (need > c->rcap && need <= 4 + (size_t)g_maxmsg) {
            uint8_t *nb = realloc(c->rbuf, need);
            if (!nb)
                tr_conn_kill(c, K_FAIL, "out of memory");
            else {
                c->rbuf = nb;
                c->rcap = need;
            }
        }
    }
}
void tr_conn_read(torrent_t *t, conn_t *c, int64_t now) {
    for (int rounds = 0; rounds < 8 && !c->dead && !g_halt; rounds++) {
        if (c->rlen == c->rcap) {
            conn_process(t, c, now);
            if (c->rlen == c->rcap)
                break;
            continue;
        }
        ssize_t k = recv(c->fd, c->rbuf + c->rlen, c->rcap - c->rlen, MSG_DONTWAIT);
        if (k == 0) {
            conn_process(t, c, now);
            if (c->dead || g_halt)
                break;
            if (c->state == PS_HANDSHAKE) {
                stats.hs_fail++;
                if (!c->incoming && !c->use_mse)
                    c->mse_hint = 1; // peers that require encryption just hang up on a plain handshake
            }
            tr_conn_kill(c, K_FAIL, c->state == PS_HANDSHAKE ? "closed by peer during handshake" : "closed by peer");
            break;
        }
        if (k < 0) {
            if (errno == EAGAIN || errno == EINTR)
                break;
            int e = errno;
            conn_process(t, c, now);
            if (c->dead || g_halt)
                break;
            if (c->state == PS_HANDSHAKE) {
                stats.hs_fail++;
                // Closing with unread handshake bytes can surface as a reset instead of EOF.
                if (e == ECONNRESET && !c->incoming && !c->use_mse && !c->rlen)
                    c->mse_hint = 1;
            }
            tr_conn_kill(c, K_FAIL, "recv: " EFMT, EARG(e));
            break;
        }
        if (c->rx_on)
            tr_mse_decrypt(c, c->rbuf + c->rlen, (size_t)k);
        c->rlen += (size_t)k;
        c->last_recv = now;
    }
    if (!g_halt)
        conn_process(t, c, now);
}
void tr_conn_close(torrent_t *t, conn_t *c, int64_t now) {
    if (c->state == PS_FREE)
        return;
    if (c->connector) {
        tr_connect_job_cancel(c->connector);
        c->connector = NULL;
        PLOG("Peer %s: connector cancelled; no session state is retained by worker", c->addr);
    }
    while (c->nrq)
        tr_req_drop(c, c->nrq - 1, 0);
    if (c->bf) {
        for (uint32_t i = 0; i < t->npieces; i++)
            if (bit(c->bf, i) && avail[i])
                avail[i]--;
        free(c->bf);
    }
    free(c->unserved);
    tr_mse_free(c);
    free(c->rbuf);
    free(c->wbuf);
    if (c->fd >= 0)
        close(c->fd);
    pthread_mutex_lock(&st_lock);
    if (c->cand >= 0 && (size_t)c->cand < ncands) {
        cand_t *cd = &cands[c->cand];
        if (c->kind == K_BAN) {
            cd->state = C_BANNED;
            stats.banned++;
        } else if (cd->state != C_BANNED) {
            cd->state = C_IDLE;
            if (c->got) {
                cd->fails = 0;
                cd->worked = 1;
                cd->retry_at = now + 10000;
            } else if (c->kind == K_IDLE)
                cd->retry_at = now + 300000;
            else if (c->kind == K_CHOKED)
                cd->retry_at = now + 120000;
            else if (c->kind == K_QUIT) {
            } else {
                if (cd->fails < 255)
                    cd->fails++;
                unsigned shift = cd->fails ? cd->fails - 1 : 0;
                if (shift > 3)
                    shift = 3;
                cd->retry_at = now + (15000LL << shift);
            }
            if (!c->incoming && c->state == PS_HANDSHAKE && !c->got) {
                if (c->use_mse && cd->mse != 3)
                    cd->mse = opts.encryption == 2 ? 1 : 2; // encrypted attempt failed too; stop trying (unless plain is not allowed)
                else if (!c->use_mse && c->mse_hint && cd->mse == 0 && opts.encryption != 3) {
                    cd->mse = 1; // retry at once, this time with message stream encryption
                    if (cd->fails)
                        cd->fails--;
                    cd->retry_at = now + 500;
                }
            }
        }
    }
    pthread_mutex_unlock(&st_lock);
    if (c->kind != K_QUIT)
        PLOG("Peer %s closed: %s (received %llu bytes, %ds)", c->addr, c->why, (unsigned long long)c->got,
             (int)((now - c->t_open) / 1000));
    memset(c, 0, sizeof *c);
    c->fd = -1;
}
int tr_conn_slot(void) {
    for (int k = 0; k < conn_cap && k < MAX_CONN; k++)
        if (conns[k].state == PS_FREE)
            return k;
    return -1;
}
void tr_conn_init(conn_t *c, int fd, uint32_t ip, uint16_t port, int cand, int state, int64_t now) {
    memset(c, 0, sizeof *c);
    c->fd = fd;
    c->ip = ip;
    c->port = port;
    c->cand = cand;
    c->state = state;
    tr_addr_str(c->addr, ip, port);
    c->t_open = c->last_recv = c->last_send = now;
    c->rcap = 65536;
    c->rbuf = malloc(c->rcap);
    if (!c->rbuf)
        tr_conn_kill(c, K_FAIL, "out of memory");
}
void tr_note_connect_error(conn_t *c, int e) {
    if (e == ECONNREFUSED)
        stats.refused++;
    else if (e == ETIMEDOUT)
        stats.timeout++;
    else if (e == ENETUNREACH || e == EHOSTUNREACH)
        stats.unreach++;
    else
        stats.other++;
    tr_conn_kill(c, K_FAIL, "connect: " EFMT, EARG(e));
}
/* 1 started, 0 capacity busy (stop scheduling this turn), -1 target deferred. */
int tr_conn_start(int ci, int64_t now) {
    int k = tr_conn_slot();
    if (k < 0)
        return 0;
    pthread_mutex_lock(&st_lock);
    uint32_t ip = cands[ci].ip;
    uint16_t port = cands[ci].port;
    /* encryption: 0 plain first, 1 encrypted first, 2 encrypted only, 3 never */
    int want_mse = opts.encryption == 3   ? 0
                   : opts.encryption == 2 ? 1
                   : opts.encryption == 1 ? cands[ci].mse != 2
                                          : cands[ci].mse == 1 || cands[ci].mse == 3;
    cands[ci].state = C_ACTIVE;
    pthread_mutex_unlock(&st_lock);
    int fd = tr_nb_socket(AF_INET, SOCK_STREAM);
    if (fd < 0) {
        int e = errno, limited = e == EMFILE || e == ENOBUFS || e == ENFILE;
        if (limited) {
            int nc = 0;
            for (int j = 0; j < MAX_CONN; j++)
                if (conns[j].state)
                    nc++;
            conn_cap = nc > 8 ? nc : 8;
            LOG("Socket limit reached (" EFMT "); limiting to %d connections", EARG(e), conn_cap);
        }
        pthread_mutex_lock(&st_lock);
        cands[ci].state = C_IDLE;
        cands[ci].retry_at = now + 15000;
        pthread_mutex_unlock(&st_lock);
        return limited ? 0 : -1;
    }
    tr_no_sigpipe(fd);
    connect_job *j = NULL;
    if (socket_compat) {
        j = tr_connect_job_start(fd, ip, port);
        if (!j) {
            int e = errno, busy = e == EAGAIN;
            if (busy) {
                tr_session_current()->ctx_connect_retry_at = now + 500;
                if (now - tr_session_current()->ctx_connect_limit_log >= 5000) {
                    tr_session_current()->ctx_connect_limit_log = now;
                    LOG("Connector capacity busy: %d active; scheduling waits 500ms instead of discarding candidates",
                        __atomic_load_n(&tr_connect_workers, __ATOMIC_ACQUIRE));
                }
            } else if (e != EALREADY)
                LOG("Cannot start peer connector: " EFMT, EARG(e));
            pthread_mutex_lock(&st_lock);
            cands[ci].state = C_IDLE;
            cands[ci].retry_at = now + (busy ? 500 : e == EALREADY ? 2000 : 15000);
            pthread_mutex_unlock(&st_lock);
            return busy ? 0 : -1;
        }
    }
    stats.attempts++;
    conn_t *c = &conns[k];
    tr_conn_init(c, j ? -1 : fd, ip, port, ci, PS_CONNECTING, now);
    c->connector = j;
    c->use_mse = want_mse;
    if (j) {
        PLOG("Peer %s: compatibility connect worker started", c->addr);
        return 1;
    }
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof sa);
    portalAddress4(&sa, ip, port);
    PLOG("Peer %s: connect started", c->addr);
    if (connect(fd, (struct sockaddr *)&sa, sizeof sa) == 0) {
        stats.ok++;
        c->state = PS_HANDSHAKE;
        tr_conn_begin_handshake(c);
    } else if (errno != EINPROGRESS && errno != EINTR && errno != EALREADY && errno != EWOULDBLOCK && errno != EAGAIN)
        tr_note_connect_error(c, errno);
    return 1;
}
void tr_conn_connect_finish(conn_t *c, int64_t now) {
    if (!c->connector)
        return;
    int fd, e;
    int64_t elapsed;
    if (!tr_connect_job_take(c->connector, &fd, &e, &elapsed))
        return;
    c->connector = NULL;
    c->fd = fd;
    PLOG("Peer %s: compatibility connect completed in %lldms: " EFMT, c->addr, (long long)elapsed, EARG(e));
    if (e) {
        tr_note_connect_error(c, e);
        return;
    }
    stats.ok++;
    c->state = PS_HANDSHAKE;
    c->last_recv = now;
    tr_conn_begin_handshake(c);
    tr_conn_flush(c, now);
}
