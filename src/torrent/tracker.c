// HTTP and UDP tracker announces.
#include "internal.h"

/* ---------------- trackers ---------------- */

static void urlenc(char *o, const uint8_t *d, int n) {
    for (int i = 0; i < n; i++)
        o += sprintf(o, "%%%02X", d[i]);
}
static size_t parse_compact(peer_t *out, size_t max, const uint8_t *s, size_t n) {
    size_t c = 0;
    for (size_t i = 0; i + 6 <= n && c < max; i += 6, c++) {
        memcpy(&out[c].ip, s + i, 4);
        out[c].port = s[i + 4] << 8 | s[i + 5];
    }
    return c;
}

/* ---------------- trackers ---------------- */

static void tracker_done(tracker_t *tr, int ok, unsigned peers, const char *why) {
    int64_t now = tr_now_ms();
    pthread_mutex_lock(&st_lock);
    tr->last_try = now;
    if (ok) {
        tr->fails = 0;
        tr->last_success = now;
        tr->last_peers = peers;
        tr->total_peers += peers;
        tr->started = 1;
        int iv = tr->interval > 0 ? tr->interval : 1800;
        if (iv < 60)
            iv = 60;
        if (iv > 3600)
            iv = 3600;
        tr->next = now + iv * 1000LL;
        snprintf(tr->status, sizeof tr->status, "%u peers", peers);
    } else {
        tr->fails++;
        int64_t back = 30000LL << (tr->fails > 7 ? 6 : tr->fails - 1);
        if (back > 1800000)
            back = 1800000;
        tr->next = now + back;
        snprintf(tr->status, sizeof tr->status, "%s", why);
    }
    pthread_mutex_unlock(&st_lock);
    if (ok)
        LOG("Tracker %s: %u peers (seeders %d, leechers %d), next announce in %ds", tr->host, peers, tr->seeders,
            tr->leechers, (int)((tr->next - now) / 1000));
    else
        LOG("Tracker %s: FAILED (%s); retry %d in %ds", tr->host, why, tr->fails, (int)((tr->next - now) / 1000));
}
unsigned tr_add_compact(const uint8_t *s, size_t n, int src) {
    unsigned c = 0;
    peer_t p[1];
    for (size_t i = 0; i + 6 <= n; i += 6) {
        parse_compact(p, 1, s + i, 6);
        c += tr_add_candidate(p[0].ip, p[0].port, src);
    }
    return c;
}
static void urlenc_bytes(char *o, const uint8_t *d, size_t n) {
    for (size_t i = 0; i < n; i++) {
        unsigned char c = d[i];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
            c == '.' || c == '~')
            *o++ = c;
        else
            o += sprintf(o, "%%%02X", c);
    }
    *o = 0;
}
static void announce_http(tracker_t *tr, torrent_t *t, int rid) {
    char ih[61], pi[61];
    urlenc(ih, t->ihash, 20);
    urlenc(pi, peer_id, 20);
    pthread_mutex_lock(&st_lock);
    uint64_t left = st_left, down = st_down, up = st_up;
    unsigned port = listen_port;
    pthread_mutex_unlock(&st_lock);
    size_t ul = strlen(tr->url) + 800;
    char *url = malloc(ul);
    if (!url) {
        tracker_done(tr, 0, 0, "out of memory");
        return;
    }
    snprintf(url, ul,
             "%s%cinfo_hash=%s&peer_id=%s&port=%u&uploaded=%llu&downloaded=%llu&left=%llu&corrupt=0&key=%08x&numwant="
             "200&compact=1&no_peer_id=1%s%s%s",
             tr->url, strchr(tr->url, '?') ? '&' : '?', ih, pi, port ? port : 6881, (unsigned long long)up,
             (unsigned long long)down, (unsigned long long)left, tracker_key, tr->started ? "" : "&event=started",
             tr->trackerid[0] ? "&trackerid=" : "", tr->trackerid);
    char why[96] = "";
    uint8_t *body = NULL;
    size_t len = 0;
    int status = tr_http_raw(url, rid, &body, &len, why, sizeof why, 0);
    const char *via = "direct";
    B *r = NULL;
    if (status == 200 && body) {
        const uint8_t *p = body;
        r = tr_bparse(&p, body + len, 0);
        if (!r || r->t != 'd' || p != body + len) {
            tr_bfree(r);
            r = NULL;
            snprintf(why, sizeof why, "invalid tracker response (%u bytes)", (unsigned)len);
        }
    } else if (status > 0)
        snprintf(why, sizeof why, "HTTP status %d", status);
    if (!r) {
        if (status != -2)
            LOG("Tracker %s: direct HTTP failed (%s)%s", tr->host, why,
                callbacks && callbacks->http ? "; trying system HTTP" : "");
        free(body);
        body = NULL;
        len = 0;
        if (callbacks && callbacks->http && !tr_quitting()) {
            via = "system";
            body = callbacks->http(callbacks->user, url, &len);
            if (body) {
                const uint8_t *p = body;
                r = tr_bparse(&p, body + len, 0);
                if (!r || r->t != 'd' || p != body + len) {
                    tr_bfree(r);
                    r = NULL;
                    snprintf(why, sizeof why, "invalid tracker response (%u bytes)", (unsigned)len);
                }
            } else if (status == -2)
                snprintf(why, sizeof why, "HTTPS request failed");
            else {
                char tmp[96];
                snprintf(tmp, sizeof tmp, "%s; system HTTP also failed", why);
                snprintf(why, sizeof why, "%s", tmp);
            }
        }
    }
    free(url);
    if (!r) {
        free(body);
        tracker_done(tr, 0, 0, why);
        return;
    }
    B *failure = tr_bget(r, "failure reason");
    if (failure && failure->t == 's') {
        snprintf(why, sizeof why, "rejected: %.*s", (int)(failure->n > 80 ? 80 : failure->n), failure->s);
        tr_bfree(r);
        free(body);
        tracker_done(tr, 0, 0, why);
        return;
    }
    B *warn = tr_bget(r, "warning message");
    if (warn && warn->t == 's')
        LOG("Tracker %s warning: %.*s", tr->host, (int)(warn->n > 160 ? 160 : warn->n), warn->s);
    B *iv = tr_bget(r, "interval"), *mi = tr_bget(r, "min interval"), *tid = tr_bget(r, "tracker id"),
      *co = tr_bget(r, "complete"), *inc = tr_bget(r, "incomplete");
    tr->interval = iv && iv->t == 'i' ? (int)(iv->i > 3600 ? 3600 : iv->i) : 1800;
    tr->min_interval = mi && mi->t == 'i' ? (int)(mi->i > 3600 ? 3600 : mi->i) : 0;
    if (tid && tid->t == 's' && tid->n < 60)
        urlenc_bytes(tr->trackerid, tid->s, tid->n);
    tr->seeders = co && co->t == 'i' ? (int)co->i : -1;
    tr->leechers = inc && inc->t == 'i' ? (int)inc->i : -1;
    unsigned got = 0, listed = 0;
    B *pe = tr_bget(r, "peers");
    if (pe && pe->t == 's') {
        listed = pe->n / 6;
        got = tr_add_compact(pe->s, pe->n, SRC_TRACKER);
    } else if (pe && pe->t == 'l')
        for (size_t i = 0; i < pe->cnt; i++) {
            B *ip = tr_bget(pe->v[i], "ip"), *po = tr_bget(pe->v[i], "port");
            if (!ip || ip->t != 's' || ip->n >= 46 || !po || po->t != 'i' || po->i < 1 || po->i > 65535)
                continue;
            char h[48];
            memcpy(h, ip->s, ip->n);
            h[ip->n] = 0;
            struct in_addr a;
            listed++;
            if (inet_pton(AF_INET, h, &a) == 1)
                got += tr_add_candidate(a.s_addr, (uint16_t)po->i, SRC_TRACKER);
        }
    LOG("Tracker %s (%s HTTP): %u peers listed, %u new", tr->host, via, listed, got);
    tr_bfree(r);
    free(body);
    tracker_done(tr, 1, listed, "");
}
/* One request/response exchange on a connected UDP socket. Returns length, 0 timeout, -1 error. */
static int udp_xchg(int fd, const uint8_t *req, size_t rl, uint8_t *rsp, size_t cap, uint32_t tx, int timeout_ms,
                    int *err) {
    *err = 0;
    if (tr_send_wait(fd, req, rl, timeout_ms) < 0) {
        *err = errno;
        return -1;
    }
    int64_t end = tr_now_ms() + timeout_ms;
    for (;;) {
        int64_t left = end - tr_now_ms();
        if (left <= 0)
            return 0;
        int w = tr_wait_fd(fd, POLLIN, (int)left);
        if (w < 0)
            return -1;
        if (w == 0)
            return 0;
        ssize_t n = recv(fd, rsp, cap, MSG_DONTWAIT);
        if (n < 0) {
            if (errno == EAGAIN || errno == EINTR)
                continue;
            *err = errno;
            return -1;
        }
        if (n >= 8 && be32(rsp + 4) == tx)
            return (int)n;
    }
}
static void announce_udp(tracker_t *tr, torrent_t *t, int rid) {
    char host[256], why[96];
    uint16_t port;
    if (tr_split_url(tr->url, "udp://", host, sizeof host, &port, 80, NULL)) {
        tracker_done(tr, 0, 0, "bad URL");
        return;
    }
    uint32_t ip;
    if (tr_resolve(host, &ip, rid)) {
        snprintf(why, sizeof why, "DNS failed for %.60s", host);
        tracker_done(tr, 0, 0, why);
        return;
    }
    int fd = tr_nb_socket(AF_INET, SOCK_DGRAM);
    if (fd < 0) {
        int e = errno;
        snprintf(why, sizeof why, "socket: " EFMT, EARG(e));
        tracker_done(tr, 0, 0, why);
        return;
    }
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof sa);
    portalAddress4(&sa, ip, port);
    if (connect(fd, (struct sockaddr *)&sa, sizeof sa) < 0) {
        int e = errno;
        close(fd);
        snprintf(why, sizeof why, "connect: " EFMT, EARG(e));
        tracker_done(tr, 0, 0, why);
        return;
    }
    uint8_t req[98], rsp[2048];
    int err = 0, n = 0;
    if (tr_now_ms() - tr->cid_time > 60000) {
        for (int attempt = 0; attempt < 2 && !tr_quitting(); attempt++) {
            uint32_t tx = tr_session_random();
            put32(req, 0x417);
            put32(req + 4, 0x27101980);
            put32(req + 8, 0);
            put32(req + 12, tx);
            n = udp_xchg(fd, req, 16, rsp, sizeof rsp, tx, attempt ? 6000 : 4000, &err);
            if (n >= 16 && be32(rsp) == 0) {
                memcpy(tr->cid, rsp + 8, 8);
                tr->cid_time = tr_now_ms();
                break;
            }
            if (n >= 8 && be32(rsp) == 3) {
                snprintf(why, sizeof why, "error: %.*s", n - 8 > 70 ? 70 : n - 8, (char *)rsp + 8);
                close(fd);
                tracker_done(tr, 0, 0, why);
                return;
            }
            if (n < 0)
                break;
        }
        if (tr_now_ms() - tr->cid_time > 60000) {
            close(fd);
            if (err == ECONNREFUSED)
                snprintf(why, sizeof why, "port unreachable (UDP refused)");
            else if (err)
                snprintf(why, sizeof why, "UDP " EFMT, EARG(err));
            else
                snprintf(why, sizeof why, "no reply from %s:%u", host, port);
            tracker_done(tr, 0, 0, why);
            return;
        }
    }
    pthread_mutex_lock(&st_lock);
    uint64_t left = st_left, down = st_down, up = st_up;
    unsigned lp = listen_port;
    pthread_mutex_unlock(&st_lock);
    uint32_t tx = tr_session_random();
    memset(req, 0, sizeof req);
    memcpy(req, tr->cid, 8);
    put32(req + 8, 1);
    put32(req + 12, tx);
    memcpy(req + 16, t->ihash, 20);
    memcpy(req + 36, peer_id, 20);
    put32(req + 56, down >> 32);
    put32(req + 60, (uint32_t)down);
    put32(req + 64, left >> 32);
    put32(req + 68, (uint32_t)left);
    put32(req + 72, up >> 32);
    put32(req + 76, (uint32_t)up);
    put32(req + 80, tr->started ? 0 : 2);
    put32(req + 88, tracker_key);
    put32(req + 92, 200);
    if (!lp)
        lp = 6881;
    req[96] = lp >> 8;
    req[97] = lp & 255;
    for (int attempt = 0; attempt < 2 && !tr_quitting(); attempt++) {
        n = udp_xchg(fd, req, 98, rsp, sizeof rsp, tx, attempt ? 8000 : 5000, &err);
        if (n != 0)
            break;
    }
    close(fd);
    if (n >= 20 && be32(rsp) == 1) {
        tr->interval = (int)be32(rsp + 8);
        tr->leechers = (int)be32(rsp + 12);
        tr->seeders = (int)be32(rsp + 16);
        unsigned listed = (n - 20) / 6, got = tr_add_compact(rsp + 20, n - 20, SRC_TRACKER);
        LOG("Tracker %s (UDP): %u peers listed, %u new", tr->host, listed, got);
        tracker_done(tr, 1, listed, "");
        return;
    }
    if (n >= 8 && be32(rsp) == 3) {
        snprintf(why, sizeof why, "error: %.*s", n - 8 > 70 ? 70 : n - 8, (char *)rsp + 8);
        tr->cid_time = 0;
    } else if (n < 0 && err == ECONNREFUSED)
        snprintf(why, sizeof why, "port unreachable (UDP refused)");
    else if (n < 0)
        snprintf(why, sizeof why, "UDP " EFMT, EARG(err));
    else {
        snprintf(why, sizeof why, "announce got no reply");
        tr->cid_time = 0;
    }
    tracker_done(tr, 0, 0, why);
}
static void tracker_loop(int udp, int rid) {
    while (!tr_quitting()) {
        int64_t now = tr_now_ms();
        tracker_t *due = NULL;
        pthread_mutex_lock(&st_lock);
        int np = need_peers;
        for (size_t i = 0; i < ntrk && !due; i++) {
            tracker_t *tr = &trk[i];
            if (tr->udp != udp)
                continue;
            if (now >= tr->next)
                due = tr;
            else if (np && tr->last_success && tr->fails == 0) {
                int gap = tr->min_interval > STARVED_REANNOUNCE_S ? tr->min_interval : STARVED_REANNOUNCE_S;
                if (now - tr->last_try >= gap * 1000LL)
                    due = tr;
            }
        }
        pthread_mutex_unlock(&st_lock);
        if (!due) {
            tr_sleep_ms(250);
            continue;
        }
        LOG("Announcing to %s", due->url);
        if (udp)
            announce_udp(due, g_t, rid);
        else
            announce_http(due, g_t, rid);
    }
}
void *tr_tracker_http_thread(void *a) {
    tr_session_bind((torrent_session *)a);
    tracker_loop(0, rids[0]);
    return NULL;
}
void *tr_tracker_udp_thread(void *a) {
    tr_session_bind((torrent_session *)a);
    tracker_loop(1, rids[1]);
    return NULL;
}

void tr_tracker_summary(char *out, size_t cap) {
    out[0] = 0;
    size_t n = 0;
    pthread_mutex_lock(&st_lock);
    if (!ntrk)
        n += snprintf(out, cap, "none");
    for (size_t i = 0; i < ntrk && n + 20 < cap; i++) {
        int w = snprintf(out + n, cap - n, "%s%s: %s", i ? "; " : "", trk[i].host,
                         trk[i].status[0] ? trk[i].status : "pending");
        if (w < 0)
            break;
        n += (size_t)w;
        if (n >= cap) {
            out[cap - 1] = 0;
            break;
        }
    }
    pthread_mutex_unlock(&st_lock);
}

static void tracker_host(const char *url, char out[64]) {
    const char *h = strstr(url, "://");
    h = h ? h + 3 : url;
    size_t n = 0;
    while (h[n] && h[n] != ':' && h[n] != '/' && h[n] != '?' && n < 63)
        n++;
    memcpy(out, h, n);
    out[n] = 0;
}
int tr_setup_trackers(torrent_t *t, int priv) {
    /* Public trackers that answered a real announce on 2026-12-25, busiest first.
       A dead one costs the UDP thread about ten seconds, so the list stays short. */
    static const char *defaults[] = {"udp://tracker.opentrackr.org:1337/announce", "udp://open.stealth.si:80/announce",
                                     "udp://tracker.torrent.eu.org:451/announce",
                                     "udp://open.tracker.cl:1337/announce", "udp://open.demonii.com:1337/announce",
                                     "udp://explodie.org:6969/announce", "udp://tracker-udp.gbitt.info:80/announce",
                                     "udp://tracker.theoks.net:6969/announce", "udp://tracker.filemail.com:6969/announce",
                                     "udp://tracker.gmi.gd:6969/announce", "udp://tracker.startwork.cv:1337/announce",
                                     "udp://tracker.bittor.pw:1337/announce"};
    size_t nd = sizeof defaults / sizeof defaults[0];
#ifdef PORTAL_HOST
    nd = 0;
#endif
    if (priv)
        nd = 0;
    trk = calloc(t->ntrackers + nd + 1, sizeof *trk);
    if (!trk)
        return -1;
    ntrk = 0;
    for (size_t i = 0; i < t->ntrackers; i++) {
        char host[64];
        tracker_host(t->trackers[i], host);
        size_t hn = strlen(host);
        if (hn >= 6 && !strcmp(host + hn - 6, ".local")) {
            LOG("Skipping provider-local tracker %s", host);
            continue;
        }
        trk[ntrk].url = t->trackers[i];
        ntrk++;
    }
    for (size_t i = 0; i < nd; i++) {
        int dup = 0;
        for (size_t j = 0; j < t->ntrackers; j++)
            if (!strcmp(t->trackers[j], defaults[i]))
                dup = 1;
        if (!dup) {
            trk[ntrk].url = defaults[i];
            ntrk++;
        }
    }
    for (size_t i = 0; i < ntrk; i++) {
        trk[i].udp = !strncmp(trk[i].url, "udp://", 6);
        tracker_host(trk[i].url, trk[i].host);
        trk[i].interval = 1800;
        trk[i].seeders = trk[i].leechers = -1;
    }
    return 0;
}
