// Bencode parser.
#include "internal.h"

/* ---------------- bencode ---------------- */

void tr_bfree(B *b) {
    if (!b)
        return;
    for (size_t i = 0; i < b->cnt; i++)
        tr_bfree(b->v[i]);
    free(b->v);
    free(b);
}
B *tr_bparse(const uint8_t **p, const uint8_t *end, int depth) {
    if (*p >= end || depth > 32)
        return NULL;
    B *b = calloc(1, sizeof *b);
    if (!b)
        return NULL;
    b->st = *p;
    int c = *(*p)++;
    if (c == 'i') {
        b->t = 'i';
        int neg = 0;
        if (*p < end && **p == '-') {
            neg = 1;
            (*p)++;
        }
        const uint8_t *start = *p;
        uint64_t v = 0;
        while (*p < end && **p >= '0' && **p <= '9') {
            unsigned digit = *(*p)++ - '0';
            if (v > ((uint64_t)LLONG_MAX - digit) / 10)
                goto bad;
            v = v * 10 + digit;
        }
        if (*p == start || *p >= end || **p != 'e' || (*start == '0' && *p - start > 1) || (neg && !v))
            goto bad;
        (*p)++;
        b->i = neg ? -(long long)v : (long long)v;
    } else if (c == 'l' || c == 'd') {
        b->t = c;
        size_t cap = 0;
        while (*p < end && **p != 'e') {
            if (b->cnt >= 131072)
                goto bad;
            B *x = tr_bparse(p, end, depth + 1);
            if (!x)
                goto bad;
            if (b->cnt == cap) {
                size_t nc = cap ? cap * 2 : 8;
                B **tmp = realloc(b->v, nc * sizeof *tmp);
                if (!tmp) {
                    tr_bfree(x);
                    goto bad;
                }
                b->v = tmp;
                cap = nc;
            }
            b->v[b->cnt++] = x;
        }
        if (*p >= end || **p != 'e')
            goto bad;
        (*p)++;
        if (c == 'd') {
            if (b->cnt % 2)
                goto bad;
            for (size_t i = 0; i < b->cnt; i += 2) {
                B *k = b->v[i];
                if (k->t != 's')
                    goto bad;
                if (i) {
                    B *q = b->v[i - 2];
                    size_t n = q->n < k->n ? q->n : k->n;
                    int cmp = memcmp(q->s, k->s, n);
                    if (cmp > 0 || (cmp == 0 && q->n >= k->n))
                        goto bad;
                }
            }
        }
    } else if (c >= '0' && c <= '9') {
        b->t = 's';
        size_t n = c - '0';
        const uint8_t *start = *p - 1;
        while (*p < end && **p >= '0' && **p <= '9') {
            unsigned d = *(*p)++ - '0';
            if (n > (MAX_META - d) / 10)
                goto bad;
            n = n * 10 + d;
        }
        if (*p >= end || **p != ':' || (c == '0' && *p - start > 1))
            goto bad;
        (*p)++;
        if (n > (size_t)(end - *p))
            goto bad;
        b->s = *p;
        b->n = n;
        *p += n;
    } else
        goto bad;
    b->en = *p;
    return b;
bad:
    tr_bfree(b);
    return NULL;
}
B *tr_bget(B *d, const char *key) {
    if (!d || d->t != 'd')
        return NULL;
    size_t kl = strlen(key);
    for (size_t k = 0; k + 1 < d->cnt; k += 2)
        if (d->v[k]->n == kl && !memcmp(d->v[k]->s, key, kl))
            return d->v[k + 1];
    return NULL;
}
