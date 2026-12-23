// DHT peer lookup (BEP 5).
#include "internal.h"

/* ---------------- DHT (BEP 5 get_peers, read-only BEP 43) ---------------- */
#define DHT_MAX 256
typedef struct {
    uint8_t id[20];
    uint32_t ip;
    uint16_t port;
    uint8_t queried, replied;
} dht_node;
static int dht_closer(const uint8_t *a, const uint8_t *b, const uint8_t *target) {
    for (int i = 0; i < 20; i++) {
        unsigned x = a[i] ^ target[i], y = b[i] ^ target[i];
        if (x != y)
            return x < y;
    }
    return 0;
}
static void dht_add(dht_node *nodes, size_t *count, const uint8_t *id, uint32_t ip, uint16_t port,
                    const uint8_t *target) {
    if (!tr_valid_peer(ip, port))
        return;
    for (size_t i = 0; i < *count; i++)
        if (nodes[i].ip == ip && nodes[i].port == port)
            return;
    size_t pos = *count;
    if (pos >= DHT_MAX) {
        pos = 0;
        for (size_t i = 1; i < *count; i++)
            if (dht_closer(nodes[pos].id, nodes[i].id, target))
                pos = i;
        if (!dht_closer(id, nodes[pos].id, target))
            return;
    } else
        ++*count;
    memcpy(nodes[pos].id, id, 20);
    nodes[pos].ip = ip;
    nodes[pos].port = port;
    nodes[pos].queried = 0;
    nodes[pos].replied = 0;
}
static void dht_set_status(const char *fmt, ...) {
    char s[120];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s, sizeof s, fmt, ap);
    va_end(ap);
    pthread_mutex_lock(&st_lock);
    snprintf(dht_status, sizeof dht_status, "%s", s);
    pthread_mutex_unlock(&st_lock);
}
static size_t dht_seed(torrent_t *t, dht_node *nodes, size_t *count, int rid) {
    uint8_t zero[20] = {0};
    size_t before = *count;
    B *bootstrap = tr_bget(t->root, "nodes");
    if (bootstrap && bootstrap->t == 'l')
        for (size_t i = 0; i < bootstrap->cnt && i < 32 && !tr_quitting(); i++) {
            B *n = bootstrap->v[i];
            if (n->t != 'l' || n->cnt != 2 || n->v[0]->t != 's' || n->v[0]->n > 250 ||
                memchr(n->v[0]->s, 0, n->v[0]->n) || n->v[1]->t != 'i' || n->v[1]->i < 1 || n->v[1]->i > 65535)
                continue;
            char host[256];
            memcpy(host, n->v[0]->s, n->v[0]->n);
            host[n->v[0]->n] = 0;
            uint32_t ip;
            if (!tr_resolve(host, &ip, rid))
                dht_add(nodes, count, zero, ip, (uint16_t)n->v[1]->i, t->ihash);
            else
                LOG("DHT: cannot resolve torrent node %s", host);
        }
#ifndef PORTAL_HOST
    const char *routers[] = {"dht.libtorrent.org", "router.bittorrent.com", "dht.transmissionbt.com",
                             "router.utorrent.com", "dht.aelitis.com"};
    const uint16_t ports[] = {25401, 6881, 6881, 6881, 6881};
    for (int i = 0; i < 5 && !tr_quitting(); i++) {
        uint32_t ip;
        if (!tr_resolve(routers[i], &ip, rid)) {
            dht_add(nodes, count, zero, ip, ports[i], t->ihash);
            char a[24];
            tr_addr_str(a, ip, ports[i]);
            LOG("DHT: bootstrap %s -> %s", routers[i], a);
        } else
            LOG("DHT: cannot resolve bootstrap router %s", routers[i]);
    }
#endif
    return *count - before;
}
void *tr_dht_thread(void *arg) {
    tr_session_bind((torrent_session *)arg);
    torrent_t *t = g_t;
    int rid = rids[2];
    dht_node *nodes = calloc(DHT_MAX, sizeof *nodes);
    int fd = tr_nb_socket(AF_INET, SOCK_DGRAM);
    if (!nodes || fd < 0) {
        int e = errno;
        LOG("DHT: cannot start: " EFMT, EARG(e));
        dht_set_status("DHT unavailable (socket error)");
        free(nodes);
        if (fd >= 0)
            close(fd);
        return NULL;
    }
    size_t count = 0;
    uint8_t local_id[20];
    tr_sha1(peer_id, 20, local_id);
    int64_t next_run = 0, last_run = 0;
    int runs = 0;
    while (!tr_quitting()) {
        int64_t now = tr_now_ms();
        pthread_mutex_lock(&st_lock);
        int np = need_peers;
        pthread_mutex_unlock(&st_lock);
        /* Normal cadence is next_run; while short of peers, rerun at most once a minute. */
        if (runs && now < next_run && !(np && now - last_run >= 60000)) {
            tr_sleep_ms(250);
            continue;
        }
        last_run = now;
        size_t alive = 0;
        for (size_t i = 0; i < count; i++)
            if (nodes[i].replied)
                nodes[alive++] = nodes[i];
        count = alive;
        if (count < 8)
            dht_seed(t, nodes, &count, rid);
        for (size_t i = 0; i < count; i++)
            nodes[i].queried = 0;
        runs++;
        if (!count) {
            if (runs == 1 || runs % 10 == 0)
                LOG("DHT: no bootstrap nodes reachable (attempt %d); retrying every minute", runs);
            dht_set_status("DHT: no bootstrap nodes (DNS failed?)");
            next_run = tr_now_ms() + 60000;
            continue;
        }
        LOG("DHT lookup %d starting with %u nodes", runs, (unsigned)count);
        struct {
            uint32_t tx, ip;
            uint16_t port;
            int64_t sent;
            int used;
        } fl[8];
        memset(fl, 0, sizeof fl);
        unsigned queries = 0, replies = 0, found = 0, newp = 0, bad_packets = 0, unmatched = 0, send_errors = 0,
                 recv_errors = 0;
        int64_t deadline = tr_now_ms() + 45000, last_progress = tr_now_ms();
        int inflight = 0;
        while (!tr_quitting() && tr_now_ms() < deadline && queries < 250) {
            int64_t tnow = tr_now_ms();
            if (tnow - last_progress >= 5000) {
                last_progress = tnow;
                LOG("DHT lookup %d progress: %u queries, %u replies, %u peers, %u in flight, %u nodes (%u send, %u "
                    "receive errors)",
                    runs, queries, replies, found, (unsigned)inflight, (unsigned)count, send_errors, recv_errors);
                dht_set_status("DHT: lookup %d, %u/%u replies", runs, replies, queries);
            }
            for (int s = 0; s < 8; s++)
                if (fl[s].used && tnow - fl[s].sent > 3000) {
                    fl[s].used = 0;
                    inflight--;
                }
            while (inflight < 8 && queries < 250) {
                size_t best = count;
                for (size_t i = 0; i < count; i++)
                    if (!nodes[i].queried && (best == count || dht_closer(nodes[i].id, nodes[best].id, t->ihash)))
                        best = i;
                if (best == count)
                    break;
                nodes[best].queried = 1;
                uint8_t req[180], *p = req;
                const char *start = "d1:ad2:id20:";
                memcpy(p, start, strlen(start));
                p += strlen(start);
                memcpy(p, local_id, 20);
                p += 20;
                const char *mid = "9:info_hash20:";
                memcpy(p, mid, strlen(mid));
                p += strlen(mid);
                memcpy(p, t->ihash, 20);
                p += 20;
                const char *tail = "e1:q9:get_peers2:roi1e1:t4:";
                memcpy(p, tail, strlen(tail));
                p += strlen(tail);
                uint32_t tx = tr_session_random();
                put32(p, tx);
                p += 4;
                memcpy(p, "1:y1:qe", 7);
                p += 7;
                struct sockaddr_in to;
                memset(&to, 0, sizeof to);
                portalAddress4(&to, nodes[best].ip, nodes[best].port);
                if (sendto(fd, req, p - req, MSG_DONTWAIT, (struct sockaddr *)&to, sizeof to) != (ssize_t)(p - req)) {
                    int e = errno;
                    char a[24];
                    tr_addr_str(a, nodes[best].ip, nodes[best].port);
                    send_errors++;
                    LOG("DHT: send to %s failed: " EFMT, a, EARG(e));
                    continue;
                }
                int s = 0;
                while (fl[s].used)
                    s++;
                fl[s].used = 1;
                fl[s].tx = tx;
                fl[s].ip = nodes[best].ip;
                fl[s].port = nodes[best].port;
                fl[s].sent = tr_now_ms();
                inflight++;
                queries++;
            }
            if (!inflight)
                break;
            int ready = tr_wait_fd(fd, POLLIN, 200);
            if (ready < 0) {
                if (!tr_quitting())
                    LOG("DHT lookup %d poll failed: " EFMT, runs, EARG(errno));
                break;
            }
            if (ready == 0)
                continue;
            for (;;) {
                uint8_t rsp[4096];
                struct sockaddr_in from;
                socklen_t fl_len = sizeof from;
                ssize_t n = recvfrom(fd, rsp, sizeof rsp, MSG_DONTWAIT, (struct sockaddr *)&from, &fl_len);
                if (n < 0) {
                    if (errno == EINTR)
                        continue;
                    if (errno == EAGAIN || errno == EWOULDBLOCK)
                        break;
                    int e = errno;
                    recv_errors++;
                    LOG("DHT: recvfrom failed: " EFMT, EARG(e));
                    break;
                }
                if (n == 0) {
                    recv_errors++;
                    LOG("DHT: ignored empty UDP datagram");
                    break;
                }
                const uint8_t *p = rsp;
                B *root = tr_bparse(&p, rsp + n, 0);
                B *tx = tr_bget(root, "t"), *y = tr_bget(root, "y"), *r = tr_bget(root, "r");
                if (!root || p != rsp + n || !tx || tx->t != 's' || tx->n != 4 || !y || y->t != 's' || y->n != 1 ||
                    y->s[0] != 'r' || !r || r->t != 'd') {
                    bad_packets++;
                    tr_bfree(root);
                    continue;
                }
                int m = -1;
                for (int s = 0; s < 8; s++)
                    if (fl[s].used && fl[s].tx == be32(tx->s) && fl[s].ip == from.sin_addr.s_addr &&
                        fl[s].port == ntohs(from.sin_port)) {
                        m = s;
                        break;
                    }
                if (m < 0) {
                    unmatched++;
                    tr_bfree(root);
                    continue;
                }
                fl[m].used = 0;
                inflight--;
                replies++;
                for (size_t i = 0; i < count; i++)
                    if (nodes[i].ip == fl[m].ip && nodes[i].port == fl[m].port) {
                        nodes[i].replied = 1;
                        B *id = tr_bget(r, "id");
                        if (id && id->t == 's' && id->n == 20)
                            memcpy(nodes[i].id, id->s, 20);
                    }
                B *values = tr_bget(r, "values");
                if (values && values->t == 'l')
                    for (size_t i = 0; i < values->cnt; i++) {
                        B *v = values->v[i];
                        if (v->t != 's' || v->n != 6)
                            continue;
                        found++;
                        newp += tr_add_compact(v->s, 6, SRC_DHT);
                    }
                B *list = tr_bget(r, "nodes");
                if (list && list->t == 's' && list->n % 26 == 0)
                    for (size_t i = 0; i + 26 <= list->n; i += 26) {
                        uint32_t ip;
                        memcpy(&ip, list->s + i + 20, 4);
                        uint16_t port = (uint16_t)(list->s[i + 24] * 256 + list->s[i + 25]);
                        dht_add(nodes, &count, list->s + i, ip, port, t->ihash);
                    }
                tr_bfree(root);
            }
        }
        LOG("DHT lookup %d: %u queries, %u replies, %u peers (%u new), %u nodes known, %u malformed, %u unmatched, %u "
            "send and %u receive errors",
            runs, queries, replies, found, newp, (unsigned)count, bad_packets, unmatched, send_errors, recv_errors);
        if (!replies)
            dht_set_status("DHT: no replies (%u queries, %u send/%u receive errors)", queries, send_errors,
                           recv_errors);
        else
            dht_set_status("DHT: %u replies, %u peers", replies, found);
        pthread_mutex_lock(&st_lock);
        np = need_peers;
        pthread_mutex_unlock(&st_lock);
        next_run = tr_now_ms() + (np ? 60000 : 300000);
    }
    close(fd);
    free(nodes);
    return NULL;
}
