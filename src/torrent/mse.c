// Message Stream Encryption (the "protocol encryption" many clients require or prefer).
//
// A 768-bit Diffie-Hellman exchange yields a shared secret from which two RC4 streams are keyed; the info hash is
// proven without sending it in clear. Both sides may then continue with RC4 or fall back to plaintext. This hides
// the BitTorrent handshake from traffic shapers and lets us talk to peers that refuse plaintext. It is obfuscation,
// not authentication, so the random numbers need not be cryptographically strong.
#include "internal.h"

/* ---------------- RC4 ---------------- */

void tr_rc4_init(rc4_t *r, const uint8_t *key, size_t n) {
    for (int i = 0; i < 256; i++)
        r->s[i] = (uint8_t)i;
    for (int i = 0, j = 0; i < 256; i++) {
        j = (j + r->s[i] + key[i % n]) & 255;
        uint8_t t = r->s[i];
        r->s[i] = r->s[j];
        r->s[j] = t;
    }
    r->i = r->j = 0;
}

void tr_rc4_crypt(rc4_t *r, uint8_t *buf, size_t n) {
    uint8_t i = r->i, j = r->j;
    for (size_t k = 0; k < n; k++) {
        i++;
        j += r->s[i];
        uint8_t t = r->s[i];
        r->s[i] = r->s[j];
        r->s[j] = t;
        buf[k] ^= r->s[(uint8_t)(r->s[i] + r->s[j])];
    }
    r->i = i;
    r->j = j;
}

// The protocol discards the first 1024 bytes of each keystream.
static void rc4_start(rc4_t *r, const uint8_t key[20]) {
    uint8_t scrap[1024] = {0};
    tr_rc4_init(r, key, 20);
    tr_rc4_crypt(r, scrap, sizeof scrap);
}

/* ---------------- 768-bit Diffie-Hellman ---------------- */

#define LIMBS 24
static const uint8_t DH_PRIME[96] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xC9, 0x0F, 0xDA, 0xA2, 0x21, 0x68,
                                     0xC2, 0x34, 0xC4, 0xC6, 0x62, 0x8B, 0x80, 0xDC, 0x1C, 0xD1, 0x29, 0x02, 0x4E, 0x08,
                                     0x8A, 0x67, 0xCC, 0x74, 0x02, 0x0B, 0xBE, 0xA6, 0x3B, 0x13, 0x9B, 0x22, 0x51, 0x4A,
                                     0x08, 0x79, 0x8E, 0x34, 0x04, 0xDD, 0xEF, 0x95, 0x19, 0xB3, 0xCD, 0x3A, 0x43, 0x1B,
                                     0x30, 0x2B, 0x0A, 0x6D, 0xF2, 0x5F, 0x14, 0x37, 0x4F, 0xE1, 0x35, 0x6D, 0x6D, 0x51,
                                     0xC2, 0x45, 0xE4, 0x85, 0xB5, 0x76, 0x62, 0x5E, 0x7E, 0xC6, 0xF4, 0x4C, 0x42, 0xE9,
                                     0xA6, 0x3A, 0x36, 0x21, 0x00, 0x00, 0x00, 0x00, 0x00, 0x09, 0x05, 0x63};

typedef struct {
    uint32_t mod[LIMBS], r2[LIMBS], n0;
} mont_t;

static void limbs_from_be(uint32_t *out, const uint8_t *in) {
    for (int i = 0; i < LIMBS; i++)
        out[i] = be32(in + 4 * (LIMBS - 1 - i));
}
static void limbs_to_be(uint8_t *out, const uint32_t *in) {
    for (int i = 0; i < LIMBS; i++)
        put32(out + 4 * (LIMBS - 1 - i), in[i]);
}
static int limbs_ge(const uint32_t *a, const uint32_t *b) {
    for (int i = LIMBS - 1; i >= 0; i--)
        if (a[i] != b[i])
            return a[i] > b[i];
    return 1;
}
static void limbs_sub(uint32_t *a, const uint32_t *b) {
    int64_t borrow = 0;
    for (int i = 0; i < LIMBS; i++) {
        int64_t d = (int64_t)a[i] - b[i] - borrow;
        borrow = d < 0;
        a[i] = (uint32_t)d;
    }
}

static void mont_setup(mont_t *m) {
    limbs_from_be(m->mod, DH_PRIME);
    uint32_t inv = m->mod[0]; // Newton iteration for the inverse of an odd number modulo 2^32
    for (int i = 0; i < 5; i++)
        inv *= 2 - m->mod[0] * inv;
    m->n0 = (uint32_t)(0 - inv);
    uint32_t x[LIMBS] = {1};
    for (int i = 0; i < 2 * 32 * LIMBS; i++) { // x = 2^(2*768) mod P, one doubling at a time
        uint32_t carry = 0;
        for (int k = 0; k < LIMBS; k++) {
            uint32_t next = x[k] >> 31;
            x[k] = x[k] << 1 | carry;
            carry = next;
        }
        if (carry || limbs_ge(x, m->mod))
            limbs_sub(x, m->mod);
    }
    memcpy(m->r2, x, sizeof x);
}

// r = a * b / 2^768 mod P (coarsely integrated operand scanning).
static void mont_mul(const mont_t *m, uint32_t *r, const uint32_t *a, const uint32_t *b) {
    uint32_t t[LIMBS + 2] = {0};
    for (int i = 0; i < LIMBS; i++) {
        uint64_t carry = 0, s;
        for (int j = 0; j < LIMBS; j++) {
            s = (uint64_t)t[j] + (uint64_t)a[j] * b[i] + carry;
            t[j] = (uint32_t)s;
            carry = s >> 32;
        }
        s = (uint64_t)t[LIMBS] + carry;
        t[LIMBS] = (uint32_t)s;
        t[LIMBS + 1] = (uint32_t)(s >> 32);
        uint32_t q = t[0] * m->n0;
        s = (uint64_t)t[0] + (uint64_t)q * m->mod[0];
        carry = s >> 32;
        for (int j = 1; j < LIMBS; j++) {
            s = (uint64_t)t[j] + (uint64_t)q * m->mod[j] + carry;
            t[j - 1] = (uint32_t)s;
            carry = s >> 32;
        }
        s = (uint64_t)t[LIMBS] + carry;
        t[LIMBS - 1] = (uint32_t)s;
        t[LIMBS] = t[LIMBS + 1] + (uint32_t)(s >> 32);
    }
    if (t[LIMBS] || limbs_ge(t, m->mod))
        limbs_sub(t, m->mod);
    memcpy(r, t, LIMBS * sizeof *r);
}

// out = base ^ exp mod P, with a 160-bit exponent (20 big-endian bytes).
static void mod_exp(uint8_t out[96], const uint8_t base[96], const uint8_t exp[20]) {
    mont_t m;
    mont_setup(&m);
    uint32_t b[LIMBS], one[LIMBS] = {1}, acc[LIMBS], bm[LIMBS];
    limbs_from_be(b, base);
    mont_mul(&m, bm, b, m.r2);    // base in Montgomery form
    mont_mul(&m, acc, one, m.r2); // 1 in Montgomery form
    for (int i = 0; i < 160; i++) {
        mont_mul(&m, acc, acc, acc);
        if (exp[i / 8] & (0x80 >> (i % 8)))
            mont_mul(&m, acc, acc, bm);
    }
    mont_mul(&m, acc, acc, one); // back to the ordinary representation
    limbs_to_be(out, acc);
}

void tr_dh_public(const uint8_t priv[20], uint8_t pub[96]) {
    uint8_t g[96] = {0};
    g[95] = 2;
    mod_exp(pub, g, priv);
}

void tr_dh_secret(const uint8_t priv[20], const uint8_t peer[96], uint8_t secret[96]) {
    mod_exp(secret, peer, priv);
}

/* ---------------- handshake ---------------- */

static void random_bytes(uint8_t *out, size_t n) {
    FILE *f = fopen("/dev/urandom", "rb");
    size_t got = f ? fread(out, 1, n, f) : 0;
    if (f)
        fclose(f);
    for (; got < n; got++)
        out[got] = (uint8_t)(tr_session_random() >> 8);
}

// SHA-1 of a label followed by up to two byte strings.
static void hash3(uint8_t out[20], const char *label, const uint8_t *a, size_t an, const uint8_t *b, size_t bn) {
    uint8_t buf[4 + 96 + 20];
    size_t n = 4;
    memcpy(buf, label, 4);
    memcpy(buf + n, a, an);
    n += an;
    if (b) {
        memcpy(buf + n, b, bn);
        n += bn;
    }
    tr_sha1(buf, n, out);
}

enum { I_YB, I_VC, I_SELECT, R_YA, R_REQ1, R_SKEY, R_HEADER, R_PADC };
#define MAX_PAD 512
#define PROVIDE_PLAIN 1u
#define PROVIDE_RC4 2u

struct mse {
    int stage, initiator;
    uint8_t priv[20], secret[96], probe[8];
    rc4_t rx, tx;
    size_t dec; // bytes at the front of the receive buffer that are already decrypted
    uint32_t provide;
    uint16_t padlen, ialen;
};

static void wq_encrypted(conn_t *c, struct mse *m, const uint8_t *data, size_t n) {
    uint8_t buf[128];
    for (size_t off = 0; off < n; off += sizeof buf) {
        size_t k = n - off < sizeof buf ? n - off : sizeof buf;
        memcpy(buf, data + off, k);
        tr_rc4_crypt(&m->tx, buf, k);
        tr_wq_raw(c, buf, k);
    }
}

static void consume(conn_t *c, struct mse *m, size_t n) {
    memmove(c->rbuf, c->rbuf + n, c->rlen - n);
    c->rlen -= n;
    m->dec = m->dec > n ? m->dec - n : 0;
}

static void decrypt_front(conn_t *c, struct mse *m, size_t n) {
    if (m->dec < n) {
        tr_rc4_crypt(&m->rx, c->rbuf + m->dec, n - m->dec);
        m->dec = n;
    }
}

static void derive_keys(struct mse *m, const uint8_t *skey) {
    uint8_t key_a[20], key_b[20], tmp[96 + 20];
    memcpy(tmp, m->secret, 96);
    memcpy(tmp + 96, skey, 20);
    hash3(key_a, "keyA", tmp, sizeof tmp, NULL, 0);
    hash3(key_b, "keyB", tmp, sizeof tmp, NULL, 0);
    rc4_start(&m->tx, m->initiator ? key_a : key_b);
    rc4_start(&m->rx, m->initiator ? key_b : key_a);
}

static void send_public(conn_t *c, struct mse *m) {
    uint8_t pub[96], pad[128], r;
    tr_dh_public(m->priv, pub);
    // Peers that look only at the first byte take 19 for a plain handshake and hang up, so open with another key.
    for (int i = 0; m->initiator && pub[0] == 19 && i < 8; i++) {
        random_bytes(m->priv, sizeof m->priv);
        tr_dh_public(m->priv, pub);
    }
    tr_wq_raw(c, pub, sizeof pub);
    random_bytes(&r, 1);
    size_t len = r % (sizeof pad + 1); // random padding hides the length of the key exchange
    random_bytes(pad, len);
    tr_wq_raw(c, pad, len);
}

static int start(conn_t *c, int initiator) {
    struct mse *m = calloc(1, sizeof *m);
    if (!m)
        return -1;
    m->initiator = initiator;
    random_bytes(m->priv, sizeof m->priv);
    c->mse = m;
    m->stage = initiator ? I_YB : R_YA;
    if (initiator)
        send_public(c, m);
    return 0;
}

int tr_mse_begin(conn_t *c) {
    return start(c, 1);
}
int tr_mse_accept(conn_t *c) {
    return start(c, 0);
}

static void send_initiator_header(conn_t *c, struct mse *m) {
    uint8_t req1[20], req2[20], req3[20], head[40];
    hash3(req1, "req1", m->secret, 96, NULL, 0);
    hash3(req2, "req2", g_t->ihash, 20, NULL, 0);
    hash3(req3, "req3", m->secret, 96, NULL, 0);
    memcpy(head, req1, 20);
    for (int i = 0; i < 20; i++)
        head[20 + i] = req2[i] ^ req3[i];
    tr_wq_raw(c, head, sizeof head);
    uint8_t body[8 + 4 + 2 + 2 + 68] = {0}; // VC, crypto_provide, len(PadC), len(IA), IA
    put32(body + 8, PROVIDE_PLAIN | PROVIDE_RC4);
    body[14] = 0;
    body[15] = 68;
    tr_build_handshake(body + 16);
    wq_encrypted(c, m, body, sizeof body);
    // What the responder's first encrypted bytes (VC, eight zeros) will look like in clear text on the wire.
    rc4_t probe = m->rx;
    memset(m->probe, 0, sizeof m->probe);
    tr_rc4_crypt(&probe, m->probe, sizeof m->probe);
}

static int fail(conn_t *c, const char *why) {
    stats.hs_fail++;
    tr_conn_kill(c, K_FAIL, "encryption handshake: %s", why);
    return -1;
}

// Hands the negotiated ciphers to the connection. select is the method the responder chose.
static void finish(conn_t *c, struct mse *m, uint32_t select, size_t ia_left) {
    c->mse = NULL;
    if (select == PROVIDE_RC4) {
        tr_rc4_crypt(&m->rx, c->rbuf + m->dec, c->rlen - m->dec);
        c->rx = m->rx;
        c->rx_on = 1;
        c->rx_left = -1;
        c->tx = m->tx;
        c->tx_on = 1;
    } else if (!m->initiator && ia_left) {
        // Plaintext was chosen, but the initial payload still arrives encrypted.
        size_t have = c->rlen - m->dec, n = have < ia_left ? have : ia_left;
        tr_rc4_crypt(&m->rx, c->rbuf + m->dec, n);
        if (n < ia_left) {
            c->rx = m->rx;
            c->rx_on = 1;
            c->rx_left = (int64_t)(ia_left - n);
        }
    }
    PLOG("Peer %s: encryption handshake done (%s)", c->addr, select == PROVIDE_RC4 ? "RC4" : "plaintext payload");
    free(m);
}

int tr_mse_step(conn_t *c) {
    struct mse *m = c->mse;
    for (;;) {
        switch (m->stage) {
        case I_YB:
            if (c->rlen < 96)
                return 0;
            tr_dh_secret(m->priv, c->rbuf, m->secret);
            consume(c, m, 96);
            derive_keys(m, g_t->ihash);
            send_initiator_header(c, m);
            m->stage = I_VC;
            break;
        case I_VC: {
            long found = -1;
            for (size_t o = 0; o + 8 <= c->rlen && o <= MAX_PAD; o++)
                if (!memcmp(c->rbuf + o, m->probe, 8)) {
                    found = (long)o;
                    break;
                }
            if (found < 0)
                return c->rlen >= MAX_PAD + 8 ? fail(c, "peer never answered") : 0;
            consume(c, m, (size_t)found + 8);
            uint8_t skip[8] = {0};
            tr_rc4_crypt(&m->rx, skip, 8); // the verification constant is spent
            m->stage = I_SELECT;
            break;
        }
        case I_SELECT: {
            if (c->rlen < 6)
                return 0;
            decrypt_front(c, m, 6);
            uint32_t select = be32(c->rbuf);
            uint16_t pad = (uint16_t)(c->rbuf[4] << 8 | c->rbuf[5]);
            if ((select != PROVIDE_PLAIN && select != PROVIDE_RC4) || pad > MAX_PAD)
                return fail(c, "unsupported selection");
            if (c->rlen < 6 + (size_t)pad)
                return 0;
            decrypt_front(c, m, 6 + (size_t)pad);
            consume(c, m, 6 + (size_t)pad);
            finish(c, m, select, 0);
            return 1;
        }
        case R_YA: {
            if (c->rlen < 96)
                return 0;
            tr_dh_secret(m->priv, c->rbuf, m->secret);
            consume(c, m, 96);
            send_public(c, m);
            m->stage = R_REQ1;
            break;
        }
        case R_REQ1: {
            uint8_t req1[20];
            hash3(req1, "req1", m->secret, 96, NULL, 0);
            long found = -1;
            for (size_t o = 0; o + 20 <= c->rlen && o <= MAX_PAD; o++)
                if (!memcmp(c->rbuf + o, req1, 20)) {
                    found = (long)o;
                    break;
                }
            if (found < 0)
                return c->rlen >= MAX_PAD + 20 ? fail(c, "no request marker") : 0;
            consume(c, m, (size_t)found + 20);
            m->stage = R_SKEY;
            break;
        }
        case R_SKEY: {
            if (c->rlen < 20)
                return 0;
            uint8_t req2[20], req3[20], want[20];
            hash3(req2, "req2", g_t->ihash, 20, NULL, 0);
            hash3(req3, "req3", m->secret, 96, NULL, 0);
            for (int i = 0; i < 20; i++)
                want[i] = req2[i] ^ req3[i];
            if (memcmp(want, c->rbuf, 20))
                return fail(c, "peer wants another torrent");
            consume(c, m, 20);
            derive_keys(m, g_t->ihash);
            m->stage = R_HEADER;
            break;
        }
        case R_HEADER: {
            if (c->rlen < 14)
                return 0;
            decrypt_front(c, m, 14);
            static const uint8_t zero[8] = {0};
            if (memcmp(c->rbuf, zero, 8))
                return fail(c, "bad verification constant");
            m->provide = be32(c->rbuf + 8);
            m->padlen = (uint16_t)(c->rbuf[12] << 8 | c->rbuf[13]);
            if (m->padlen > MAX_PAD)
                return fail(c, "oversized padding");
            m->stage = R_PADC;
            break;
        }
        case R_PADC: {
            size_t head = 14 + (size_t)m->padlen + 2;
            if (c->rlen < head)
                return 0;
            decrypt_front(c, m, head);
            m->ialen = (uint16_t)(c->rbuf[head - 2] << 8 | c->rbuf[head - 1]);
            uint32_t select = m->provide & PROVIDE_RC4 ? PROVIDE_RC4 : m->provide & PROVIDE_PLAIN ? PROVIDE_PLAIN : 0;
            if (!select)
                return fail(c, "no usable crypto method");
            consume(c, m, head);
            uint8_t reply[8 + 4 + 2] = {0}; // VC, crypto_select, len(PadD)
            put32(reply + 8, select);
            wq_encrypted(c, m, reply, sizeof reply);
            finish(c, m, select, m->ialen);
            return 1;
        }
        default:
            return fail(c, "internal error");
        }
    }
}

void tr_mse_free(conn_t *c) {
    free(c->mse);
    c->mse = NULL;
}

/* Called for every chunk of data read from the socket once the handshake has chosen RC4. */
void tr_mse_decrypt(conn_t *c, uint8_t *buf, size_t n) {
    if (!c->rx_on)
        return;
    size_t k = c->rx_left < 0 || (size_t)c->rx_left > n ? n : (size_t)c->rx_left;
    tr_rc4_crypt(&c->rx, buf, k);
    if (c->rx_left >= 0) {
        c->rx_left -= (int64_t)k;
        if (!c->rx_left)
            c->rx_on = 0;
    }
}
