// Plain HTTP client for tracker requests.
#include "internal.h"

/* ---------------- raw HTTP client (plain http only) ---------------- */
int tr_split_url(const char *url, const char *scheme, char *host, size_t hcap, uint16_t *port, uint16_t defport,
                 const char **path) {
    size_t sl = strlen(scheme);
    if (strncmp(url, scheme, sl))
        return -1;
    const char *h = url + sl, *e = h;
    while (*e && *e != ':' && *e != '/' && *e != '?')
        e++;
    size_t hl = e - h;
    if (!hl || hl >= hcap)
        return -1;
    memcpy(host, h, hl);
    host[hl] = 0;
    *port = defport;
    if (*e == ':') {
        char *end;
        long p = strtol(e + 1, &end, 10);
        if (p < 1 || p > 65535)
            return -1;
        *port = (uint16_t)p;
        e = end;
    }
    if (path)
        *path = *e ? e : "/";
    return 0;
}
static const char *hdr_find(const char *h, const char *end, const char *name) {
    size_t nl = strlen(name);
    for (const char *p = h; p && p < end;) {
        const char *eol = strstr(p, "\r\n");
        if (!eol || eol > end)
            eol = end;
        if ((size_t)(eol - p) > nl && tr_ci_eq(p, name, nl) && p[nl] == ':') {
            p += nl + 1;
            while (*p == ' ' || *p == '\t')
                p++;
            return p;
        }
        p = eol + 2;
    }
    return NULL;
}
/* Decodes a chunked body in place. Returns 1 complete, 0 need more, -1 malformed. */
static int unchunk(uint8_t *b, size_t n, size_t *outlen) {
    size_t i = 0, o = 0;
    for (;;) {
        size_t j = i;
        while (j + 1 < n && !(b[j] == '\r' && b[j + 1] == '\n'))
            j++;
        if (j + 1 >= n)
            return 0;
        char *end;
        unsigned long long len = strtoull((const char *)b + i, &end, 16);
        if (end == (char *)b + i)
            return -1;
        i = j + 2;
        if (!len) {
            *outlen = o;
            return 1;
        }
        if (len > n || i + len + 2 > n)
            return 0;
        memmove(b + o, b + i, (size_t)len);
        o += len;
        i += len + 2;
    }
}
/* GET over plain HTTP. Returns HTTP status (body malloc'd) or -1 on network failure, -2 when unsupported (https). */
int tr_http_raw(const char *url, int rid, uint8_t **body, size_t *blen, char *why, size_t whycap, int depth) {
    *body = NULL;
    *blen = 0;
    char host[256];
    uint16_t port;
    const char *path;
    if (!strncmp(url, "https://", 8)) {
        snprintf(why, whycap, "https");
        return -2;
    }
    if (tr_split_url(url, "http://", host, sizeof host, &port, 80, &path)) {
        snprintf(why, whycap, "bad URL");
        return -1;
    }
    uint32_t ip;
    if (tr_resolve(host, &ip, rid)) {
        snprintf(why, whycap, "DNS failed for %.60s", host);
        return -1;
    }
    int err;
    int fd = tr_tcp_open(ip, port, 8000, &err);
    if (fd < 0) {
        snprintf(why, whycap, "connect: " EFMT, EARG(err));
        return -1;
    }
    size_t rcap = strlen(path) + strlen(host) + 200;
    char *req = malloc(rcap);
    if (!req) {
        close(fd);
        snprintf(why, whycap, "out of memory");
        return -1;
    }
    char hp[16] = "";
    if (port != 80)
        snprintf(hp, sizeof hp, ":%u", port);
    int rl = snprintf(req, rcap,
                      "GET %s HTTP/1.1\r\nHost: %s%s\r\nUser-Agent: NULL_store/1.1\r\nAccept-Encoding: "
                      "identity\r\nConnection: close\r\n\r\n",
                      path, host, hp);
    if (tr_send_wait(fd, req, rl, 8000)) {
        int e = errno;
        free(req);
        close(fd);
        snprintf(why, whycap, "send: " EFMT, EARG(e));
        return -1;
    }
    free(req);
    size_t cap = 16384, n = 0;
    uint8_t *buf = malloc(cap + 1);
    if (!buf) {
        close(fd);
        snprintf(why, whycap, "out of memory");
        return -1;
    }
    int64_t end = tr_now_ms() + 15000;
    size_t hlen = 0;
    long long clen = -1;
    int chunked = 0, status = 0, done = 0;
    while (!done) {
        int64_t left = end - tr_now_ms();
        if (left <= 0) {
            snprintf(why, whycap, "response timed out");
            goto bad;
        }
        int w = tr_wait_fd(fd, POLLIN, (int)left);
        if (w < 0) {
            snprintf(why, whycap, "cancelled");
            goto bad;
        }
        if (w == 0)
            continue;
        if (n == cap) {
            if (cap >= 4u * 1024 * 1024) {
                snprintf(why, whycap, "response too large");
                goto bad;
            }
            cap *= 2;
            uint8_t *nb = realloc(buf, cap + 1);
            if (!nb) {
                snprintf(why, whycap, "out of memory");
                goto bad;
            }
            buf = nb;
        }
        ssize_t k = recv(fd, buf + n, cap - n, MSG_DONTWAIT);
        if (k < 0) {
            if (errno == EAGAIN || errno == EINTR)
                continue;
            int e = errno;
            snprintf(why, whycap, "recv: " EFMT, EARG(e));
            goto bad;
        }
        if (k == 0)
            done = 1;
        else
            n += k;
        buf[n] = 0;
        if (!hlen) {
            uint8_t *he = (uint8_t *)strstr((char *)buf, "\r\n\r\n");
            if (!he) {
                if (done) {
                    snprintf(why, whycap, "truncated headers");
                    goto bad;
                }
                continue;
            }
            hlen = he - buf + 4;
            if (strncmp((char *)buf, "HTTP/1.", 7) || n < 12) {
                snprintf(why, whycap, "not an HTTP response");
                goto bad;
            }
            status = atoi((char *)buf + 9);
            const char *cl = hdr_find((char *)buf, (char *)buf + hlen, "Content-Length");
            if (cl)
                clen = strtoll(cl, NULL, 10);
            const char *te = hdr_find((char *)buf, (char *)buf + hlen, "Transfer-Encoding");
            if (te && tr_ci_eq(te, "chunked", 7))
                chunked = 1;
            if ((status == 301 || status == 302 || status == 303 || status == 307 || status == 308)) {
                const char *loc = hdr_find((char *)buf, (char *)buf + hlen, "Location");
                close(fd);
                fd = -1;
                if (!loc || depth >= 3) {
                    snprintf(why, whycap, "redirect %d without usable location", status);
                    free(buf);
                    return -1;
                }
                const char *le = loc;
                while (*le && *le != '\r' && *le != '\n')
                    le++;
                size_t ll = le - loc;
                char *next = malloc(ll + 300);
                if (!next) {
                    free(buf);
                    return -1;
                }
                if (*loc == '/')
                    snprintf(next, ll + 300, "http://%s%s%.*s", host, hp, (int)ll, loc);
                else
                    snprintf(next, ll + 300, "%.*s", (int)ll, loc);
                LOG("HTTP %s: redirect %d -> %.200s", host, status, next);
                free(buf);
                int r = tr_http_raw(next, rid, body, blen, why, whycap, depth + 1);
                free(next);
                return r;
            }
        }
        if (hlen) {
            size_t bl = n - hlen;
            if (chunked) {
                uint8_t *tmp = malloc(bl + 1);
                if (!tmp) {
                    snprintf(why, whycap, "out of memory");
                    goto bad;
                }
                memcpy(tmp, buf + hlen, bl);
                size_t ol;
                int u = unchunk(tmp, bl, &ol);
                if (u < 0) {
                    free(tmp);
                    snprintf(why, whycap, "bad chunked encoding");
                    goto bad;
                }
                if (u == 1) {
                    tmp[ol] = 0;
                    close(fd);
                    free(buf);
                    *body = tmp;
                    *blen = ol;
                    return status;
                }
                free(tmp);
                if (done) {
                    snprintf(why, whycap, "truncated chunked body");
                    goto bad;
                }
            } else if (clen >= 0 && (long long)bl >= clen)
                done = 1;
            if (done && !chunked) {
                if (clen >= 0 && (long long)bl < clen) {
                    snprintf(why, whycap, "truncated body (%u of %lld bytes)", (unsigned)bl, clen);
                    goto bad;
                }
                size_t keep = clen >= 0 ? (size_t)clen : bl;
                memmove(buf, buf + hlen, keep);
                buf[keep] = 0;
                close(fd);
                *body = buf;
                *blen = keep;
                return status;
            }
        }
    }
bad:
    if (fd >= 0)
        close(fd);
    free(buf);
    return -1;
}
