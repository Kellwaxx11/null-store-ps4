// Swarm event loop.
#include "internal.h"

/* Verified pieces plus the blocks received for unfinished ones, so the size moves while a large piece arrives. Only the
   last verified piece makes it whole. */
static uint64_t received_bytes(void) {
    uint64_t n = g_have_bytes;
    if (g_nhave == g_t->npieces)
        return n;
    for (int a = 0; a < nact; a++) {
        const active_t *p = &act[a];
        n += (uint64_t)p->ngot * BLOCK;
        if (p->got[p->nblocks - 1])
            n -= BLOCK - blen(p, p->nblocks - 1);
    }
    return n < g_t->total ? n : g_t->total - 1;
}
void tr_report_now(const char *phase, unsigned peers) {
    if (callbacks && callbacks->progress)
        callbacks->progress(callbacks->user, phase, received_bytes(), g_t->total, peers);
    if (callbacks && callbacks->traffic)
        callbacks->traffic(callbacks->user, stats.payload_bytes);
}
unsigned tr_active_peers(void) {
    unsigned n = 0;
    for (int k = 0; k < MAX_CONN; k++)
        if (conns[k].state == PS_ACTIVE && !conns[k].dead)
            n++;
    return n;
}

static void make_listener(int *lfd) {
    if (socket_compat) {
        *lfd = -1;
        LOG("Incoming listener disabled in compatibility mode; outgoing peer connections remain enabled");
        return;
    }
    *lfd = -1;
    for (int p = 6881; p <= 6890; p++) {
        int fd = tr_nb_socket(AF_INET, SOCK_STREAM);
        if (fd < 0) {
            int e = errno;
            LOG("Listener socket failed: " EFMT, EARG(e));
            return;
        }
        tr_no_sigpipe(fd);
        int yes = 1;
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
        struct sockaddr_in sa;
        memset(&sa, 0, sizeof sa);
#ifdef PORTAL_HOST
        struct in_addr lo;
        inet_pton(AF_INET, "127.0.0.1", &lo);
        portalAddress4(&sa, lo.s_addr, p == 6890 ? 0 : p);
#else
        portalAddress4(&sa, htonl(INADDR_ANY), p == 6890 ? 0 : p);
#endif
        if (bind(fd, (struct sockaddr *)&sa, sizeof sa) == 0 && listen(fd, 16) == 0) {
            socklen_t sl = sizeof sa;
            getsockname(fd, (struct sockaddr *)&sa, &sl);
            pthread_mutex_lock(&st_lock);
            listen_port = ntohs(sa.sin_port);
            pthread_mutex_unlock(&st_lock);
            *lfd = fd;
            LOG("Listening for incoming peers on TCP port %u", ntohs(sa.sin_port));
            return;
        }
        close(fd);
    }
    LOG("Cannot listen for incoming peers; continuing with outgoing connections only");
}

/* Token buckets for the speed limits: a second of budget at most, so a pause does not become a burst. */
static void refill_tokens(int64_t now) {
    torrent_session *s = tr_session_current();
    int64_t dt = now - s->ctx_rate_clock;
    s->ctx_rate_clock = now;
    if (dt <= 0)
        return;
    if (dt > 1000)
        dt = 1000;
    if (opts.down_limit) {
        s->ctx_down_tokens += (double)opts.down_limit * (double)dt / 1000.0;
        if (s->ctx_down_tokens > opts.down_limit)
            s->ctx_down_tokens = opts.down_limit;
    }
    if (opts.up_limit) {
        s->ctx_up_tokens += (double)opts.up_limit * (double)dt / 1000.0;
        if (s->ctx_up_tokens > opts.up_limit)
            s->ctx_up_tokens = opts.up_limit;
    }
}

/* Answer the blocks a peer asked for. Under an upload limit each peer gets one block per pass, so none starves the others. */
static void serve_uploads(torrent_t *t, conn_t *c) {
    if (tr_hasher_saving()) // a read can wait as long as the flush that is running; the requests stay queued
        return;
    while (c->nup && c->wlen < 128 * 1024 && !c->dead && !c->am_choking && opts.upload) {
        if (opts.up_limit && up_tokens <= 0)
            break;
        preq_t r = c->up[0];
        memmove(c->up, c->up + 1, (size_t)(--c->nup) * sizeof r);
        uint8_t *blk = malloc(13 + r.len);
        if (!blk)
            break;
        put32(blk, 9 + r.len);
        blk[4] = 7;
        put32(blk + 5, r.piece);
        put32(blk + 9, r.off);
        if (tr_prove_piece(t, r.piece) > 0) {
            free(blk);
            LOG("Seeding stopped: piece %u on disk does not match the torrent", r.piece);
            tr_fail(TORRENT_SEED_DAMAGED);
            io_failed = 1;
            break;
        }
        if (tr_io_range(t, (uint64_t)r.piece * t->plen + r.off, blk + 13, r.len, 0)) {
            free(blk);
            break;
        }
        tr_wq(c, blk, 13 + r.len);
        free(blk);
        if (c->dead)
            break;
        c->pending_upload += r.len;
        if (opts.up_limit) {
            up_tokens -= r.len;
            break;
        }
    }
}

// A request is only lost once the peer has had time to send everything queued ahead of it: at least
// REQUEST_TIMEOUT_MIN_MS, longer for a slow peer with a deep queue, and the old 60 seconds while its speed is unknown.
#define REQUEST_TIMEOUT_MIN_MS 20000
#define REQUEST_TIMEOUT_MAX_MS 60000
static int64_t request_timeout_ms(const conn_t *c) {
    int64_t timeout = REQUEST_TIMEOUT_MAX_MS;
    if (c->rate > 1024)
        timeout = (int64_t)((double)c->nrq * BLOCK * 2000.0 / c->rate);
    if (timeout < REQUEST_TIMEOUT_MIN_MS)
        timeout = REQUEST_TIMEOUT_MIN_MS;
    if (timeout > REQUEST_TIMEOUT_MAX_MS)
        timeout = REQUEST_TIMEOUT_MAX_MS;
#ifdef PORTAL_HOST
    if (getenv("PORTAL_TEST_FAST_TIMEOUT"))
        timeout = 1000;
#endif
    return timeout;
}

static int running_swarms; /* torrents exchanging data in this process, downloads and seeds */

int tr_swarm(torrent_t *t) {
    B *pf = tr_bget(tr_bget(t->root, "info"), "private");
    int priv = pf && pf->t == 'i' && pf->i == 1;
    g_t = t;
    __atomic_store_n(&g_quit, 0, __ATOMIC_RELEASE);
    g_halt = g_stopped = 0;
    g_private = priv;
    g_last_block = 0;
    g_up_bytes = 0;
    memset(&stats, 0, sizeof stats);
    conns = calloc(MAX_CONN, sizeof *conns);
    if (!conns) {
        tr_fail("Out of memory allocating peer slots");
        return -1;
    }
    memset(conns, 0, MAX_CONN * sizeof *conns);
    for (int k = 0; k < MAX_CONN; k++)
        conns[k].fd = -1;
    conn_cap = opts.max_conn;
    const int sharing = __atomic_add_fetch(&running_swarms, 1, __ATOMIC_ACQ_REL);
    peer_log_budget = 60;
    size_t bl = (t->npieces + 7) / 8;
    g_maxmsg = (uint32_t)((1 + bl > 9 + 131072 ? 1 + bl : 9 + 131072) + 16);
    uint32_t piece_budget = PROCESS_PIECE_BYTES / (uint32_t)sharing;
    if (piece_budget > 16u * 1024 * 1024)
        piece_budget = 16u * 1024 * 1024;
    act_cap = (int)(piece_budget / t->plen);
    if (act_cap < 1)
        act_cap = 1;
    if (act_cap > 64)
        act_cap = 64;
    pthread_mutex_lock(&st_lock);
    cands = calloc(MAX_CAND, sizeof *cands);
    ncands = 0;
    memset(src_count, 0, sizeof src_count);
    need_peers = 1;
    listen_port = 0;
    st_left = t->total - g_have_bytes;
    st_down = 0;
    st_up = 0;
    tracker_key = (tr_session_random() << 16) ^ tr_session_random();
    snprintf(dht_status, sizeof dht_status, priv ? "DHT off (private torrent)" : !opts.dht ? "DHT off (turned off in Settings)" : "DHT starting");
    pthread_mutex_unlock(&st_lock);
    act = calloc((size_t)act_cap, sizeof *act);
    act_flag = calloc(t->npieces, 1);
    avail = calloc(t->npieces, sizeof *avail);
    nact = 0;
    int64_t last_idle_check = 0;
    int rc = -1, lfd = -1, resume_ready = 0, stalled = 0;
    int64_t shutdown_start = 0;
    pthread_t th[4];
    int th_ok[4] = {0, 0, 0, 0};
    if (!cands || !act || !act_flag || !avail || tr_setup_trackers(t, priv)) {
        tr_fail("Out of memory starting torrent");
        goto cleanup;
    }
    if (tr_checkpoint_restore(t)) {
        if (tr_stopped())
            g_stopped = 1;
        goto cleanup;
    }
    resume_ready = 1;
    tr_checkpoint_save(t);
    if (tr_init_socket_transport()) {
        tr_fail("Socket transport probe failed; see torrent.log");
        goto cleanup;
    }
    make_listener(&lfd);
    tr_hasher_start(t);
    LOG("Swarm start: %u trackers (%s), DHT %s, max %d connections, %d active pieces", (unsigned)ntrk,
        priv ? "private" : "public", priv ? "off" : "on", MAX_CONN, act_cap);
    for (size_t i = 0; i < ntrk; i++)
        LOG("  tracker %u: %s", (unsigned)i + 1, trk[i].url);
    {
        pthread_attr_t attr;
        pthread_attr_init(&attr);
        pthread_attr_setstacksize(&attr, 256 * 1024);
        int hh = 0, hu = 0;
        for (size_t i = 0; i < ntrk; i++) {
            if (trk[i].udp)
                hu = 1;
            else
                hh = 1;
        }
        void *(*fn[4])(void *) = {tr_tracker_http_thread, tr_tracker_udp_thread, tr_dht_thread, tr_portmap_thread};
        int want[4] = {hh, hu, !priv && opts.dht, lfd >= 0 && opts.port_forward && tr_portmap_enabled()};
        const char *nm[4] = {"HTTP tracker", "UDP tracker", "DHT", "port mapping"};
        for (int i = 0; i < 4; i++)
            if (want[i]) {
                int e = pthread_create(&th[i], &attr, fn[i], tr_session_current());
                if (e)
                    LOG("Cannot start %s thread: " EFMT, nm[i], EARG(e));
                else
                    th_ok[i] = 1;
            }
        pthread_attr_destroy(&attr);
    }
    int64_t seed_start = 0, last_seed_report = 0, accept_retry_at = 0;
    int conn_share = conn_cap;
    int64_t start = tr_now_ms(), last_stop = 0, last_report = 0, last_status = start, last_choke = 0, last_opt = 0,
            last_rate = start, last_eval = 0, last_budget = start;
    tr_session_current()->ctx_rate_clock = start;
    down_tokens = opts.down_limit;
    up_tokens = opts.up_limit;
    unsigned eligible = 0;
    size_t known = 0;
    uint64_t rate_mark = 0;
    double g_rate = 0;
    int cursor = 0;
    struct pollfd pfd[MAX_CONN + 1];
    int pmap[MAX_CONN + 1];
    int64_t woke = 0;
    while (!g_halt && !io_failed) {
        int64_t now = tr_now_ms();
        /* Nothing below may wait for the drive or a lock for long: every peer waits with it. */
        if (woke && now - woke >= 1000)
            LOG("Transfer loop was held up for %lldms", (long long)(now - woke));
        if (now - last_stop >= 50) {
            last_stop = now;
            if (tr_stopped()) {
                g_stopped = 1;
                LOG("Stop request observed; closing active peer and tracker workers");
                break;
            }
        }
        tr_checkpoint_request(t, now);
        if (now - last_budget >= 60000) {
            last_budget = now;
            peer_log_budget += 20;
            if (peer_log_budget > 60)
                peer_log_budget = 60;
        }
        if (now - last_eval >= 1000) {
            last_eval = now;
            unsigned useful = 0;
            for (int k = 0; k < MAX_CONN; k++)
                if (conns[k].state == PS_ACTIVE && conns[k].wanted)
                    useful++;
            pthread_mutex_lock(&st_lock);
            eligible = 0;
            known = ncands;
            for (size_t i = 0; i < ncands; i++)
                if (cands[i].state == C_IDLE && cands[i].retry_at <= now)
                    eligible++;
            /* A seed has nothing to fetch: the normal announce interval is enough. */
            need_peers = g_nhave < t->npieces && useful < MIN_USEFUL_PEERS && eligible < MIN_ELIGIBLE_PEERS;
            st_left = t->total - g_have_bytes;
            st_up = g_up_bytes;
            pthread_mutex_unlock(&st_lock);
        }
        /* timeouts */
        for (int k = 0; k < MAX_CONN; k++) {
            conn_t *c = &conns[k];
            if (!c->state || c->dead)
                continue;
            tr_conn_connect_finish(c, now);
            if (c->dead)
                continue;
            if (c->state == PS_CONNECTING && now - c->t_open > 10000) {
                stats.timeout++;
                tr_conn_kill(c, K_FAIL, "connect timed out after 10s");
                continue;
            }
            if (c->state == PS_HANDSHAKE && now - c->last_recv > 10000) {
                stats.hs_fail++;
                tr_conn_kill(c, K_FAIL, "handshake timed out after 10s without data");
                continue;
            }
            if (c->state != PS_ACTIVE)
                continue;
            if (now - c->last_recv > 180000) {
                tr_conn_kill(c, K_FAIL, "peer silent for 180s");
                continue;
            }
            if (c->am_interested || c->peer_interested)
                c->last_interest = now;
            if (c->peer_choking && c->am_interested && now - c->since_choked > 150000 && eligible) {
                stats.choked_out++;
                tr_conn_kill(c, K_CHOKED, "kept us choked for 150s");
                continue;
            }
            if (!c->am_interested && !c->peer_interested && now - c->last_interest > 120000 && eligible) {
                stats.idle_out++;
                tr_conn_kill(c, K_IDLE, "has no pieces we need");
                continue;
            }
            int64_t timeout = request_timeout_ms(c);
            for (int i = c->nrq - 1; i >= 0; i--)
                if (now - c->rq[i].sent > timeout) {
                    if (!c->snubbed)
                        PLOG("Peer %s: request timed out after %ds; reducing its queue", c->addr,
                             (int)(timeout / 1000));
                    c->snubbed = 1;
                    tr_req_expire(c, i);
                }
            if (now - c->last_send > 90000) {
                uint8_t z[4] = {0, 0, 0, 0};
                tr_wq(c, z, 4);
            }
        }
        /* new outgoing connections */
        {
            int open = 0, half = 0;
            for (int k = 0; k < MAX_CONN; k++)
                if (conns[k].state) {
                    open++;
                    if (conns[k].state != PS_ACTIVE && !conns[k].incoming)
                        half++;
                }
            int max_half = socket_compat ? 12 : MAX_HALF;
            int share = PROCESS_CONN / __atomic_load_n(&running_swarms, __ATOMIC_ACQUIRE);
            if (share < 4)
                share = 4;
            conn_share = share < conn_cap ? share : conn_cap;
            for (int attempted = 0; now >= tr_session_current()->ctx_connect_retry_at && open < conn_share &&
                                    half < max_half && attempted < 8;
                 attempted++) {
                int ci = -1;
                pthread_mutex_lock(&st_lock);
                for (int pass = 0; pass < 3 && ci < 0; pass++)
                    for (size_t s = 0; s < ncands; s++) {
                        size_t i = (cursor + s) % ncands;
                        cand_t *cd = &cands[i];
                        if (cd->state != C_IDLE || cd->retry_at > now)
                            continue;
                        if (pass == 0 && !cd->worked)
                            continue;
                        if (pass == 1 && cd->fails)
                            continue;
                        ci = (int)i;
                        cursor = (int)((i + 1) % ncands);
                        break;
                    }
                pthread_mutex_unlock(&st_lock);
                if (ci < 0)
                    break;
                int began = tr_conn_start(ci, now);
                if (!began)
                    break;
                if (began > 0) {
                    open++;
                    half++;
                }
            }
        }
        /* choking: reciprocate with the 4 best peers plus one optimistic slot */
        if (now - last_choke >= 10000) {
            last_choke = now;
            int order[MAX_CONN], n = 0;
            for (int k = 0; k < MAX_CONN; k++)
                if (conns[k].state == PS_ACTIVE && !conns[k].dead && conns[k].peer_interested)
                    order[n++] = k;
            for (int i = 0; i < n; i++)
                for (int j = i + 1; j < n; j++)
                    if (conns[order[j]].rate > conns[order[i]].rate) {
                        int x = order[i];
                        order[i] = order[j];
                        order[j] = x;
                    }
            if (now - last_opt >= 30000 && n > 4) {
                last_opt = now;
                for (int k = 0; k < MAX_CONN; k++)
                    conns[k].optimistic = 0;
                conns[order[4 + tr_session_random() % (n - 4)]].optimistic = 1;
            }
            for (int i = 0; i < n; i++) {
                conn_t *c = &conns[order[i]];
                int want = opts.upload && (i < 4 || c->optimistic);
                if (want && c->am_choking) {
                    c->am_choking = 0;
                    tr_msg(c, 1, NULL, 0);
                } else if (!want && !c->am_choking) {
                    c->am_choking = 1;
                    c->nup = 0;
                    tr_msg(c, 0, NULL, 0);
                }
            }
            for (int k = 0; k < MAX_CONN; k++) {
                conn_t *c = &conns[k];
                if (c->state == PS_ACTIVE && !c->peer_interested && !c->am_choking) {
                    c->am_choking = 1;
                    c->nup = 0;
                    tr_msg(c, 0, NULL, 0);
                }
            }
        }
        if (now - last_rate >= 2000) {
            double dt = (double)(now - last_rate);
            last_rate = now;
            for (int k = 0; k < MAX_CONN; k++) {
                conn_t *c = &conns[k];
                if (!c->state)
                    continue;
                double inst = (double)(c->got - c->rate_mark) * 1000.0 / dt;
                c->rate = c->rate * 0.6 + inst * 0.4;
                c->rate_mark = c->got;
            }
            double inst = (double)(stats.payload_bytes - rate_mark) * 1000.0 / dt;
            g_rate = g_rate * 0.6 + inst * 0.4;
            rate_mark = stats.payload_bytes;
        }
        for (int k = 0; k < MAX_CONN; k++) {
            conn_t *c = &conns[k];
            if (c->state && !c->dead) {
                tr_fill_requests(t, c, now);
                if (c->state != PS_CONNECTING)
                    tr_conn_flush(c, now);
            }
        }
        /* poll */
        int np = 0;
        if (lfd >= 0 && now >= accept_retry_at) {
            pfd[np].fd = lfd;
            pfd[np].events = POLLIN;
            pfd[np].revents = 0;
            pmap[np++] = -1;
        }
        for (int k = 0; k < MAX_CONN; k++) {
            conn_t *c = &conns[k];
            if (!c->state || c->dead || c->connector)
                continue;
            pfd[np].fd = c->fd;
            pfd[np].events = c->state == PS_CONNECTING ? POLLOUT : (short)(POLLIN | (c->wlen ? POLLOUT : 0));
            pfd[np].revents = 0;
            pmap[np++] = k;
        }
        int pr = poll(pfd, (nfds_t)np, tr_hasher_pending() ? 10 : 100);
        if (pr < 0 && errno != EINTR) {
            int e = errno;
            LOG("poll failed: " EFMT, EARG(e));
            tr_sleep_ms(100);
        }
        woke = now = tr_now_ms();
        const int was_saving = tr_hasher_saving();
        tr_hasher_collect(t, now);
        if (was_saving && !tr_hasher_saving())
            for (int k = 0; k < MAX_CONN; k++)
                if (conns[k].state == PS_ACTIVE && !conns[k].dead)
                    serve_uploads(t, &conns[k]); /* what peers asked for during the save; the next pass sends it */
        for (int i = 0; pr > 0 && i < np && !g_halt; i++) {
            if (!pfd[i].revents)
                continue;
            if (pmap[i] < 0) {
                for (int a = 0; a < 16; a++) {
                    struct sockaddr_in from;
                    socklen_t fl = sizeof from;
                    int fd = tr_nb_accept(lfd, (struct sockaddr *)&from, &fl);
                    if (fd < 0) {
                        if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
                            int e = errno;
                            LOG("Peer accept failed: " EFMT "; pausing incoming peers for 5s", EARG(e));
                            accept_retry_at = now + 5000; /* poll would report the same error again at once */
                        }
                        break;
                    }
                    int used = 0;
                    for (int j = 0; j < MAX_CONN; j++)
                        used += conns[j].state != 0;
                    int k = used < conn_share ? tr_conn_slot() : -1;
                    if (k < 0) {
                        close(fd);
                        continue;
                    }
                    tr_no_sigpipe(fd);
                    stats.incoming++;
                    tr_conn_init(&conns[k], fd, from.sin_addr.s_addr, ntohs(from.sin_port), -1, PS_HANDSHAKE, now);
                    conns[k].incoming = 1;
                }
                continue;
            }
            conn_t *c = &conns[pmap[i]];
            if (!c->state || c->dead)
                continue;
            if (pfd[i].revents & POLLNVAL) { /* never clears by itself: poll would return at once forever */
                tr_conn_kill(c, K_FAIL, "socket is no longer valid");
                continue;
            }
            if (c->state == PS_CONNECTING) {
                int e = 0;
                socklen_t el = sizeof e;
                if (getsockopt(c->fd, SOL_SOCKET, SO_ERROR, &e, &el) < 0)
                    e = errno;
                if (e) {
                    tr_note_connect_error(c, e);
                    continue;
                }
                if (!(pfd[i].revents & POLLOUT))
                    continue;
                stats.ok++;
                c->state = PS_HANDSHAKE;
                c->last_recv = now;
                tr_conn_begin_handshake(c);
                tr_conn_flush(c, now);
                continue;
            }
            if (pfd[i].revents & (POLLIN | POLLHUP | POLLERR))
                tr_conn_read(t, c, now);
            if (g_halt)
                break;
            if (!c->dead) {
                tr_fill_requests(t, c, now);
                serve_uploads(t, c);
                tr_conn_flush(c, now);
            }
        }
        if (g_halt)
            break;
        if (opts.down_limit || opts.up_limit) {
            /* A speed limit holds work back until its budget refills, with or without a poll event. */
            refill_tokens(now);
            for (int k = 0; k < MAX_CONN && !g_halt; k++) {
                conn_t *c = &conns[k];
                if (c->state != PS_ACTIVE || c->dead)
                    continue;
                tr_fill_requests(t, c, now);
                serve_uploads(t, c);
                tr_conn_flush(c, now);
            }
        }
        for (int k = 0; k < MAX_CONN; k++)
            if (conns[k].state && conns[k].dead)
                tr_conn_close(t, &conns[k], now);
        if (g_nhave == t->npieces) {
            /* Seeding (Settings > Torrent client): the files are made whole and reported complete, then peers keep being
               served until the ratio or the time is reached, or stopped() says so. */
            if (!opts.seed_mode || tr_hasher_pending())
                break;
            if (!seed_start && tr_hasher_saving())
                continue; /* the last save writes the same index */
            if (!seed_start) {
                if (tr_finish_files(t))
                    break;
                seed_start = now;
                LOG("Download complete; seeding %s", opts.seed_mode == 1   ? "until the upload ratio is reached"
                                                     : opts.seed_mode == 2 ? "for the chosen time"
                                                                           : "until stopped");
                if (callbacks->completed)
                    callbacks->completed(callbacks->user);
            }
            const uint64_t shared = opts.seed_uploaded + g_up_bytes;
            const uint64_t spent = opts.seed_elapsed_ms + (uint64_t)(now - seed_start);
            if (callbacks->seeding && (!last_seed_report || now - last_seed_report >= 1000)) {
                last_seed_report = now;
                callbacks->seeding(callbacks->user, shared, spent);
            }
            if (opts.seed_mode == 1   ? shared * 100 >= (uint64_t)opts.seed_value * t->total
                : opts.seed_mode == 2 ? spent >= (uint64_t)opts.seed_value * 60000
                                      : 0) {
                if (callbacks->seeding)
                    callbacks->seeding(callbacks->user, shared, spent);
                LOG("Seeding finished: %llu bytes uploaded in %lld s", (unsigned long long)g_up_bytes,
                    (long long)((now - seed_start) / 1000));
                break;
            }
        }
        /* progress */
        if (now - last_report >= 500) {
            last_report = now;
            unsigned peers = 0, choking = 0;
            for (int k = 0; k < MAX_CONN; k++)
                if (conns[k].state == PS_ACTIVE) {
                    peers++;
                    if (conns[k].peer_choking)
                        choking++;
                }
            char ph[200];
            if (seed_start)
                snprintf(ph, sizeof ph, "Seeding: %u peers, %llu MB uploaded", peers,
                         (unsigned long long)((opts.seed_uploaded + g_up_bytes) / (1024 * 1024)));
            else if (g_last_block && now - g_last_block < 10000)
                snprintf(ph, sizeof ph, "Downloading");
            else if (!known) {
                unsigned ok = 0, bad = 0;
                char ds[120];
                pthread_mutex_lock(&st_lock);
                for (size_t i = 0; i < ntrk; i++) {
                    if (trk[i].last_success)
                        ok++;
                    else if (trk[i].fails)
                        bad++;
                }
                snprintf(ds, sizeof ds, "%s", dht_status);
                pthread_mutex_unlock(&st_lock);
                snprintf(ph, sizeof ph, "Finding peers (trackers: %u ok, %u failing; %s)", ok, bad, ds);
            } else if (!peers)
                snprintf(ph, sizeof ph, "Connecting to peers: 0 connected, %u known", (unsigned)known);
            else
                snprintf(ph, sizeof ph, "Waiting for peers to send data: %u connected, %u choking us", peers, choking);
            tr_report_now(ph, peers);
        }
        if (now - last_status >= (now - start < 60000 ? 5000 : 30000)) {
            last_status = now;
            unsigned peers = 0, half = 0, unchoked = 0, sending = 0, queued = 0, window = 0;
            for (int k = 0; k < MAX_CONN; k++) {
                if (conns[k].state == PS_ACTIVE) {
                    peers++;
                    if (conns[k].last_block && now - conns[k].last_block < 5000)
                        sending++;
                    if (!conns[k].peer_choking) {
                        unchoked++;
                        if (conns[k].am_interested) {
                            queued += conns[k].nrq;
                            window += conns[k].request_window;
                        }
                    }
                } else if (conns[k].state)
                    half++;
            }
            char ts[400], ds[120];
            tr_tracker_summary(ts, sizeof ts);
            pthread_mutex_lock(&st_lock);
            snprintf(ds, sizeof ds, "%s", dht_status);
            unsigned s0 = src_count[0], s1 = src_count[1], s2 = src_count[2], s3 = src_count[3];
            pthread_mutex_unlock(&st_lock);
            LOG("Status: %u/%u pieces, %.1f KB/s, %u peers (%u unchoked us, %u connecting), %u known (tracker %u, DHT "
                "%u, PEX %u, saved %u), %u eligible; connects %u ok/%u tried (refused %u, timeout %u, unreachable %u, "
                "other %u); handshake fails %u, choked-out %u, incoming %u, hash fails %u",
                g_nhave, t->npieces, g_rate / 1024, peers, unchoked, half, (unsigned)known, s0, s1, s2, s3, eligible,
                stats.ok, stats.attempts, stats.refused, stats.timeout, stats.unreach, stats.other, stats.hs_fail,
                stats.choked_out, stats.incoming, stats.hashfail);
            LOG("Transport: %s; %u completed handshakes, %llu payload blocks / %llu bytes, %d connector workers "
                "(process total), %u senders in 5s, %u/%u requests in flight, %llu late requests",
                socket_compat ? "compatibility" : "descriptor nonblocking", stats.handshakes,
                (unsigned long long)stats.blocks, (unsigned long long)stats.payload_bytes,
                __atomic_load_n(&tr_connect_workers, __ATOMIC_ACQUIRE), sending, queued, window,
                (unsigned long long)stats.late_requests);
            LOG("Trackers: %s | %s", ts, ds);
        }
        int64_t quiet = now - (g_last_block > start ? g_last_block : start);
        int64_t minute = 60000;
#ifdef PORTAL_HOST
        if (getenv("PORTAL_TEST_FAST_IDLE")) minute = 100;
#endif
        if (!seed_start && callbacks->yield_if_idle) {
            const int64_t threshold = (known ? opts.stall_minutes : opts.no_peers_minutes) * minute;
            if (quiet >= threshold && now - last_idle_check >= 1000) {
                last_idle_check = now;
                if (callbacks->yield_if_idle(callbacks->user)) {
                    stalled = 1;
                    break;
                }
            }
            continue;
        }
        if (!seed_start && !known && now - start > (int64_t)opts.no_peers_minutes * 60000) {
            char ts[200], ds[120];
            tr_tracker_summary(ts, sizeof ts);
            pthread_mutex_lock(&st_lock);
            snprintf(ds, sizeof ds, "%s", dht_status);
            pthread_mutex_unlock(&st_lock);
            snprintf(last_error, sizeof last_error, "No peers found after %u min. Trackers: %s. %s.%s", opts.no_peers_minutes, ts, ds,
                     LOG_HINT);
            LOG("FAILED: %s", last_error);
            stalled = 1;
            break;
        }
        if (!seed_start && known && quiet > (int64_t)opts.stall_minutes * 60000) {
            snprintf(last_error, sizeof last_error,
                     "Found %u peers but none sent data for %u min (%u refused, %u timed out, %u handshake failed, %u "
                     "kept us choked).%s",
                     (unsigned)known, opts.stall_minutes, stats.refused, stats.timeout, stats.hs_fail, stats.choked_out, LOG_HINT);
            LOG("FAILED: %s", last_error);
            stalled = 1;
            break;
        }
    }
    rc = g_nhave == t->npieces ? 0 : stalled ? 2 : -1;
cleanup:
    shutdown_start = tr_now_ms();
    if (th_ok[3]) { // release the router mapping while the network helpers still work
        tr_portmap_request_stop();
        pthread_join(th[3], NULL);
        th_ok[3] = 0;
    }
    __atomic_store_n(&g_quit, 1, __ATOMIC_RELEASE);
    tr_platform_abort(rids);
    {
        int64_t now = tr_now_ms();
        for (int k = 0; k < MAX_CONN; k++)
            if (conns[k].state) {
                tr_conn_kill(&conns[k], K_QUIT, "shutdown");
                tr_conn_close(t, &conns[k], now);
            }
    }
    if (lfd >= 0)
        close(lfd);
    for (int i = 0; i < 4; i++)
        if (th_ok[i])
            pthread_join(th[i], NULL);
    tr_hasher_stop(t, tr_now_ms());
    if (resume_ready)
        tr_checkpoint_save(t);
    if (socket_compat)
        LOG("Compatibility shutdown: %d connector workers still completing kernel calls (no torrent state retained)",
            __atomic_load_n(&tr_connect_workers, __ATOMIC_ACQUIRE));
    if (g_stopped)
        LOG("Swarm stop completed after %lld ms", (long long)(tr_now_ms() - shutdown_start));
    LOG("Swarm end: %u/%u pieces, %llu blocks received, %llu bytes uploaded, %u peers known, %u handshakes, %u hash "
        "fails, %llu late requests%s",
        g_nhave, t->npieces, (unsigned long long)stats.blocks, (unsigned long long)g_up_bytes, (unsigned)ncands,
        stats.handshakes, stats.hashfail, (unsigned long long)stats.late_requests, g_stopped ? " (stopped)" : "");
    __atomic_sub_fetch(&running_swarms, 1, __ATOMIC_ACQ_REL);
    if (act)
        for (int a = nact - 1; a >= 0; a--)
            tr_act_free(a);
    free(act);
    act = NULL;
    free(act_flag);
    act_flag = NULL;
    free(avail);
    avail = NULL;
    free(conns);
    conns = NULL;
    pthread_mutex_lock(&st_lock);
    free(cands);
    cands = NULL;
    ncands = 0;
    free(trk);
    trk = NULL;
    ntrk = 0;
    pthread_mutex_unlock(&st_lock);
    return rc;
}
