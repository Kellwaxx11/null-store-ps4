// SHA-1.
#include "internal.h"

typedef struct {
    uint32_t h[5];
    uint64_t len;
    uint8_t buf[64];
    size_t n;
} sha1_t;

#define ROL(x, n) (((x) << (n)) | ((x) >> (32 - (n))))
#define LOAD_BE32(p) ((uint32_t)(p)[0] << 24 | (uint32_t)(p)[1] << 16 | (uint32_t)(p)[2] << 8 | (uint32_t)(p)[3])

// The four round functions of FIPS 180-4.
#define F_CH(b, c, d) ((d) ^ ((b) & ((c) ^ (d))))
#define F_PARITY(b, c, d) ((b) ^ (c) ^ (d))
#define F_MAJ(b, c, d) (((b) & (c)) | ((d) & ((b) | (c))))

// The message schedule is kept as a sliding window of 16 words instead of an 80-word array.
#define SCHEDULE(i) (w[(i) & 15] = ROL(w[((i) + 13) & 15] ^ w[((i) + 8) & 15] ^ w[((i) + 2) & 15] ^ w[(i) & 15], 1))

#define ROUND(f, k, x)                                                                                                 \
    do {                                                                                                               \
        uint32_t t = ROL(a, 5) + f(b, c, d) + e + (k) + (x);                                                           \
        e = d;                                                                                                         \
        d = c;                                                                                                         \
        c = ROL(b, 30);                                                                                                \
        b = a;                                                                                                         \
        a = t;                                                                                                         \
    } while (0)

static void sha1_block(sha1_t *ctx, const uint8_t *p) {
    uint32_t w[16];
    uint32_t a = ctx->h[0], b = ctx->h[1], c = ctx->h[2], d = ctx->h[3], e = ctx->h[4];
    int i = 0;
    for (; i < 16; i++) {
        w[i] = LOAD_BE32(p + 4 * i);
        ROUND(F_CH, 0x5A827999u, w[i]);
    }
    for (; i < 20; i++)
        ROUND(F_CH, 0x5A827999u, SCHEDULE(i));
    for (; i < 40; i++)
        ROUND(F_PARITY, 0x6ED9EBA1u, SCHEDULE(i));
    for (; i < 60; i++)
        ROUND(F_MAJ, 0x8F1BBCDCu, SCHEDULE(i));
    for (; i < 80; i++)
        ROUND(F_PARITY, 0xCA62C1D6u, SCHEDULE(i));
    ctx->h[0] += a;
    ctx->h[1] += b;
    ctx->h[2] += c;
    ctx->h[3] += d;
    ctx->h[4] += e;
}

static void sha1_init(sha1_t *c) {
    c->h[0] = 0x67452301;
    c->h[1] = 0xEFCDAB89;
    c->h[2] = 0x98BADCFE;
    c->h[3] = 0x10325476;
    c->h[4] = 0xC3D2E1F0;
    c->len = 0;
    c->n = 0;
}

static void sha1_update(sha1_t *c, const uint8_t *d, size_t l) {
    c->len += l;
    if (c->n) {
        size_t k = 64 - c->n;
        if (k > l)
            k = l;
        memcpy(c->buf + c->n, d, k);
        c->n += k;
        d += k;
        l -= k;
        if (c->n < 64)
            return;
        sha1_block(c, c->buf);
        c->n = 0;
    }
    // Whole blocks are hashed straight from the caller's buffer.
    for (; l >= 64; d += 64, l -= 64)
        sha1_block(c, d);
    if (l) {
        memcpy(c->buf, d, l);
        c->n = l;
    }
}

static void sha1_final(sha1_t *c, uint8_t out[20]) {
    uint64_t bits = c->len * 8;
    uint8_t pad = 0x80;
    sha1_update(c, &pad, 1);
    pad = 0;
    while (c->n != 56)
        sha1_update(c, &pad, 1);
    uint8_t lb[8];
    for (int i = 0; i < 8; i++)
        lb[i] = bits >> (56 - 8 * i);
    sha1_update(c, lb, 8);
    for (int i = 0; i < 5; i++) {
        out[i * 4] = c->h[i] >> 24;
        out[i * 4 + 1] = c->h[i] >> 16;
        out[i * 4 + 2] = c->h[i] >> 8;
        out[i * 4 + 3] = c->h[i];
    }
}

void tr_sha1(const uint8_t *d, size_t l, uint8_t out[20]) {
    sha1_t c;
    sha1_init(&c);
    sha1_update(&c, d, l);
    sha1_final(&c, out);
}
