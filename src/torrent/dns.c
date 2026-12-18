// Name resolution.
#include "internal.h"

/* ---------------- DNS ---------------- */

#ifndef PORTAL_HOST
static size_t dns_skip(const uint8_t *r, size_t n, size_t o) {
    while (o < n) {
        uint8_t l = r[o];
        if (!l)
            return o + 1;
        if ((l & 0xC0) == 0xC0)
            return o + 2 <= n ? o + 2 : 0;
        if (l & 0xC0)
            return 0;
        o += 1 + (size_t)l;
    }
    return 0;
}
/* Plain UDP DNS A query, used when the system resolver fails. */
static int dns_raw(uint32_t server, const char *host, uint32_t *ip) {
    uint8_t q[300];
    uint16_t id = (uint16_t)tr_session_random();
    size_t n = 12;
    memset(q, 0, 12);
    q[0] = id >> 8;
    q[1] = id;
    q[2] = 1;
    q[5] = 1;
    for (const char *p = host; *p;) {
        const char *dot = strchr(p, '.');
        size_t l = dot ? (size_t)(dot - p) : strlen(p);
        if (!l || l > 63 || n + l + 6 > sizeof q)
            return -1;
        q[n++] = (uint8_t)l;
        memcpy(q + n, p, l);
        n += l;
        p += l;
        if (*p == '.')
            p++;
    }
    q[n++] = 0;
    q[n++] = 0;
    q[n++] = 1;
    q[n++] = 0;
    q[n++] = 1;
    int fd = tr_nb_socket(AF_INET, SOCK_DGRAM);
    if (fd < 0)
        return -1;
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof sa);
    portalAddress4(&sa, server, 53);
    int rc = -1;
    if (connect(fd, (struct sockaddr *)&sa, sizeof sa) < 0 || tr_sock_send(fd, q, n) != (ssize_t)n)
        goto out;
    int64_t end = tr_now_ms() + 2000;
    while (tr_now_ms() < end) {
        if (tr_wait_fd(fd, POLLIN, (int)(end - tr_now_ms())) <= 0)
            break;
        uint8_t r[1500];
        ssize_t k = recv(fd, r, sizeof r, MSG_DONTWAIT);
        if (k < 12)
            continue;
        if ((r[0] << 8 | r[1]) != id || !(r[2] & 0x80))
            continue;
        if (r[3] & 0x0F)
            break;
        unsigned qd = r[4] << 8 | r[5], an = r[6] << 8 | r[7];
        size_t o = 12;
        for (unsigned i = 0; i < qd && o; i++) {
            o = dns_skip(r, k, o);
            if (o)
                o += 4;
        }
        for (unsigned i = 0; i < an && o && o < (size_t)k; i++) {
            o = dns_skip(r, k, o);
            if (!o || o + 10 > (size_t)k)
                break;
            unsigned type = r[o] << 8 | r[o + 1], cls = r[o + 2] << 8 | r[o + 3], rl = r[o + 8] << 8 | r[o + 9];
            o += 10;
            if (o + rl > (size_t)k)
                break;
            if (type == 1 && cls == 1 && rl == 4) {
                memcpy(ip, r + o, 4);
                rc = 0;
                goto out;
            }
            o += rl;
        }
        break;
    }
out:
    close(fd);
    return rc;
}
static int system_resolve(int rid, const char *host, uint32_t *ip) {
    OrbisNetInAddr a;
    int r = sceNetResolverStartNtoa(rid, host, &a, 0, 0, 0);
    if (r >= 0) {
        *ip = a.s_addr;
        return 0;
    }
    LOG("DNS %s: system resolver error 0x%08x; retrying", host, (unsigned)r);
    if (tr_quitting())
        return -1;
    r = sceNetResolverStartNtoa(rid, host, &a, 5, 2, 0);
    if (r >= 0) {
        *ip = a.s_addr;
        return 0;
    }
    LOG("DNS %s: system resolver retry error 0x%08x; trying direct DNS", host, (unsigned)r);
    uint32_t servers[4];
    int ns = 0;
    OrbisNetCtlInfo info;
    sceNetCtlInit();
    for (int code = 17; code <= 18; code++) {
        memset(&info, 0, sizeof info);
        if (sceNetCtlGetInfo(code, &info) >= 0) {
            char s[17];
            memcpy(s, info.primary_dns, 16);
            s[16] = 0;
            if (code == 18) {
                memcpy(s, info.secondary_dns, 16);
                s[16] = 0;
            }
            struct in_addr ia;
            if (inet_pton(AF_INET, s, &ia) == 1 && ia.s_addr)
                servers[ns++] = ia.s_addr;
        }
    }
    struct in_addr ia;
    if (inet_pton(AF_INET, "1.1.1.1", &ia) == 1)
        servers[ns++] = ia.s_addr;
    if (inet_pton(AF_INET, "8.8.8.8", &ia) == 1)
        servers[ns++] = ia.s_addr;
    for (int i = 0; i < ns && !tr_quitting(); i++) {
        if (!dns_raw(servers[i], host, ip)) {
            char a2[24];
            tr_addr_str(a2, servers[i], 53);
            LOG("DNS %s: resolved via direct query to %s", host, a2);
            return 0;
        }
    }
    LOG("DNS %s: all resolution methods failed", host);
    return -1;
}
#endif
int tr_resolve(const char *host, uint32_t *ip, int rid) {
    struct in_addr a;
    if (inet_pton(AF_INET, host, &a) == 1) {
        *ip = a.s_addr;
        return 0;
    }
    if (strlen(host) >= sizeof dns_cache[0].host)
        return -1;
    int64_t now = tr_now_ms();
    pthread_mutex_lock(&st_lock);
    for (int i = 0; i < 32; i++)
        if (dns_cache[i].host[0] && !strcmp(dns_cache[i].host, host) && dns_cache[i].until > now) {
            int ok = dns_cache[i].ok;
            *ip = dns_cache[i].ip;
            pthread_mutex_unlock(&st_lock);
            return ok ? 0 : -1;
        }
    pthread_mutex_unlock(&st_lock);
    int rc;
#ifdef PORTAL_HOST
    (void)rid;
    struct addrinfo hints, *ai = NULL;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    rc = getaddrinfo(host, NULL, &hints, &ai) ? -1 : 0;
    if (!rc) {
        *ip = ((struct sockaddr_in *)ai->ai_addr)->sin_addr.s_addr;
        freeaddrinfo(ai);
    }
    if (rc)
        LOG("DNS %s: lookup failed", host);
#else
    rc = system_resolve(rid, host, ip);
#endif
    if (tr_quitting())
        return -1;
    pthread_mutex_lock(&st_lock);
    dns_entry *e = &dns_cache[dns_next++ % 32];
    snprintf(e->host, sizeof e->host, "%s", host);
    e->ok = !rc;
    e->ip = rc ? 0 : *ip;
    e->until = tr_now_ms() + (rc ? 5 : 30) * 60000LL;
    pthread_mutex_unlock(&st_lock);
    return rc;
}
