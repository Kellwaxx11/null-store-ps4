// Piece/file I/O and verification of existing data.
#include "internal.h"

int tr_io_range(torrent_t *t, uint64_t off, uint8_t *buf, size_t n, int wr) {
    for (size_t i = 0; i < t->nfiles && n; i++) {
        tfile_t *f = &t->files[i];
        if (off >= f->off + f->len)
            continue;
        if (off < f->off)
            return -1;
        uint64_t fo = off - f->off;
        size_t k = f->len - fo;
        if (k > n)
            k = n;
        size_t done = 0;
        while (done < k) {
            ssize_t r =
                wr ? pwrite(f->fd, buf + done, k - done, fo + done) : pread(f->fd, buf + done, k - done, fo + done);
            if (r < 0 && errno == EINTR)
                continue;
            if (r <= 0) {
                if (wr) {
                    io_failed = 1;
                    tr_fail("Disk write failed. Check free space.");
                }
                return -1;
            }
            if (wr)
                __atomic_store_n(&f->dirty, 1, __ATOMIC_RELEASE);
            done += r;
        }
        buf += k;
        off += k;
        n -= k;
    }
    return n ? -1 : 0;
}
uint32_t tr_piece_len(torrent_t *t, uint32_t i) {
    return (i == t->npieces - 1) ? (uint32_t)(t->total - (uint64_t)i * t->plen) : t->plen;
}
uint32_t tr_count_have(torrent_t *t) {
    uint32_t c = 0;
    for (uint32_t i = 0; i < t->npieces; i++)
        c += t->have[i];
    return c;
}

uint64_t tr_have_bytes(torrent_t *t) {
    uint64_t n = 0;
    for (uint32_t i = 0; i < t->npieces; i++)
        if (t->have[i])
            n += tr_piece_len(t, i);
    return n;
}
void tr_report(torrent_t *t, const char *phase, unsigned peers) {
    if (callbacks && callbacks->progress)
        callbacks->progress(callbacks->user, phase, tr_have_bytes(t), t->total, peers);
}
/* The resume index lists pieces that matched their hash when they arrived, and it is written after their data was
   flushed. Hashing all of them again on every start takes minutes on a console, so a few of them have to do, as long
   as the files still reach as far as the saved pieces. */
#define SAMPLE_PIECES 8
#define SAMPLE_BYTES (32u * 1024 * 1024)
static int saved_files_whole(torrent_t *t) {
    for (size_t i = 0; i < t->nfiles; i++) {
        tfile_t *f = &t->files[i];
        if (!f->len)
            continue;
        uint32_t first = (uint32_t)(f->off / t->plen), p = (uint32_t)((f->off + f->len - 1) / t->plen);
        while (p > first && !t->resume->indexed[p])
            p--;
        if (!t->resume->indexed[p])
            continue;
        uint64_t end = (uint64_t)(p + 1) * t->plen;
        if (end > f->off + f->len)
            end = f->off + f->len;
        if (f->on_disk < end - f->off)
            return 0;
    }
    return 1;
}
static int piece_on_disk(torrent_t *t, uint32_t i, uint8_t *buf, uint64_t *read_bytes) {
    uint8_t h[20];
    uint32_t n = tr_piece_len(t, i);
    if (tr_io_range(t, (uint64_t)i * t->plen, buf, n, 0))
        return 0;
    *read_bytes += n;
    tr_sha1(buf, n, h);
    return !memcmp(h, t->hashes + (size_t)i * 20, 20);
}
// Hashes pieces spread evenly over the saved ones, always with the first and the last.
static int saved_sample_matches(torrent_t *t, uint8_t *buf, uint64_t *read_bytes) {
    uint32_t saved = 0, want = SAMPLE_BYTES / t->plen, seen = 0, taken = 0;
    for (uint32_t i = 0; i < t->npieces; i++)
        saved += t->resume->indexed[i];
    want = want > SAMPLE_PIECES ? SAMPLE_PIECES : want < 2 ? 2 : want;
    if (want > saved)
        want = saved;
    for (uint32_t i = 0; i < t->npieces && taken < want && !tr_stopped(); i++) {
        if (!t->resume->indexed[i])
            continue;
        if (seen++ != (want > 1 ? (uint32_t)((uint64_t)taken * (saved - 1) / (want - 1)) : 0))
            continue;
        taken++;
        if (!piece_on_disk(t, i, buf, read_bytes))
            return 0;
    }
    return 1;
}
int tr_recheck(torrent_t *t) {
    uint8_t *buf = malloc(t->plen);
    if (!buf)
        return -1;
    if (t->resume && opts.full_check)
        t->resume->valid = 0;
    int indexed = t->resume && t->resume->valid;
    uint64_t work = 0, checked = 0, read_bytes = 0;
    unsigned rejected = 0;
    int64_t start = tr_now_ms(), last = start;
    if (indexed && saved_files_whole(t) && saved_sample_matches(t, buf, &read_bytes)) {
        free(buf);
        if (tr_stopped())
            return -1;
        memcpy(t->have, t->resume->indexed, t->npieces);
        LOG("File verification: resume index, %llu bytes read, the sampled pieces match, %lldms",
            (unsigned long long)read_bytes, (long long)(tr_now_ms() - start));
        return 0;
    }
    if (indexed)
        LOG("The files do not match the resume index; checking every saved piece");
    for (uint32_t i = 0; i < t->npieces; i++)
        if (!indexed || t->resume->indexed[i])
            work += tr_piece_len(t, i);
    char phase[100];
    snprintf(phase, sizeof phase, indexed ? "Verifying saved pieces: 0%%" : "Checking files: 0%% (full scan)");
    tr_report(t, phase, 0);
    for (uint32_t i = 0; i < t->npieces && !tr_stopped(); i++) {
        if (indexed && !t->resume->indexed[i])
            continue;
        uint32_t n = tr_piece_len(t, i);
        t->have[i] = piece_on_disk(t, i, buf, &read_bytes);
        if (indexed && !t->have[i])
            rejected++;
        checked += n;
        int64_t now = tr_now_ms();
        if (now - last >= 200 || checked == work) {
            last = now;
            unsigned percent = work ? (unsigned)(checked * 100 / work) : 100;
            snprintf(phase, sizeof phase, indexed ? "Verifying saved pieces: %u%%" : "Checking files: %u%% (full scan)",
                     percent);
            tr_report(t, phase, 0);
        }
    }
    LOG("File verification: %s, %llu bytes read, %u saved pieces rejected, %lldms%s",
        indexed ? "resume index" : "full scan", (unsigned long long)read_bytes, rejected,
        (long long)(tr_now_ms() - start), tr_stopped() ? " (stopped)" : "");
    free(buf);
    return tr_stopped() ? -1 : 0;
}

/* seed_only: every piece is offered, and hashed before its first byte leaves. */
int tr_assume_complete(torrent_t *t) {
    t->unproven = malloc(t->npieces);
    if (!t->unproven)
        return -1;
    memset(t->unproven, 1, t->npieces);
    memset(t->have, 1, t->npieces);
    return 0;
}
int tr_prove_piece(torrent_t *t, uint32_t i) {
    if (!t->unproven || !t->unproven[i])
        return 0;
    uint32_t n = tr_piece_len(t, i);
    uint8_t h[20], *buf = malloc(n);
    if (!buf)
        return -1;
    int bad = tr_io_range(t, (uint64_t)i * t->plen, buf, n, 0);
    if (!bad) {
        tr_sha1(buf, n, h);
        bad = memcmp(h, t->hashes + (size_t)i * 20, 20) != 0;
    }
    free(buf);
    if (bad)
        return 1;
    t->unproven[i] = 0;
    return 0;
}

// Checks a finished piece against its hash and writes it out. Safe to call from the hasher thread: it only reads the
// buffer and torrent metadata and writes through the file descriptors.
int tr_piece_store(torrent_t *t, uint32_t idx, const uint8_t *buf, uint32_t len, int *err) {
    uint8_t h[20];
    tr_sha1(buf, len, h);
    if (memcmp(h, t->hashes + (size_t)idx * 20, 20))
        return PIECE_BAD_HASH;
    if (tr_io_range(t, (uint64_t)idx * t->plen, (uint8_t *)buf, len, 1)) {
        *err = errno;
        return PIECE_WRITE_FAILED;
    }
    return PIECE_OK;
}
