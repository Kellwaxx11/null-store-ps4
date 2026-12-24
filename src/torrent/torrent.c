// Public entry point.
#include "internal.h"
#include "../torrent_magnet.h"

int tr_magnet_identity(const unsigned char *data, size_t length, char out[41]) {
    return magnet_identity(data, length, out);
}

int torrent_is_magnet(const unsigned char *data, size_t length) {
    return magnet_is_uri(data, length);
}

/* Every piece is verified: make the files whole on disk. Nonzero on failure. */
int tr_finish_files(torrent_t *t) {
    for (size_t i = 0; i < t->nfiles; i++) {
        if (ftruncate(t->files[i].fd, t->files[i].len) || fsync(t->files[i].fd)) {
            tr_fail("Could not flush completed files to disk");
            return -1;
        }
    }
    tr_checkpoint_save(t, 1);
    return 0;
}

static int download(torrent_t *t) {
    LOG("Torrent: %s, %llu bytes, %u pieces of %u bytes, %u files, %u trackers", t->name, (unsigned long long)t->total,
        t->npieces, t->plen, (unsigned)t->nfiles, (unsigned)t->ntrackers);
    if (tr_recheck(t))
        return -1;
    g_nhave = tr_count_have(t);
    g_have_bytes = tr_have_bytes(t);
    LOG("Existing data: %u/%u pieces verified", g_nhave, t->npieces);
    uint64_t left = t->total - g_have_bytes;
    struct statvfs fs;
    if (left) {
        errno = 0;
        if (statvfs(output_dir, &fs) == 0) {
            uint64_t unit = fs.f_frsize ? fs.f_frsize : fs.f_bsize;
            uint64_t available = (uint64_t)fs.f_bavail * unit;
            LOG("STORAGE path=%s needed=%llu available=%llu free_blocks=%llu blocks=%llu block_size=%llu", output_dir,
                (unsigned long long)left, (unsigned long long)available, (unsigned long long)fs.f_bavail,
                (unsigned long long)fs.f_blocks, (unsigned long long)unit);
            if (left > available) {
                char message[256];
                snprintf(message, sizeof message,
                         "Not enough free space at download location: need %llu MB, available %llu MB",
                         (unsigned long long)(left / (1024 * 1024)), (unsigned long long)(available / (1024 * 1024)));
                tr_fail(message);
                return -1;
            }
        } else {
            int storageError = errno;
            LOG("STORAGE statvfs failed path=%s errno=%d (%s)", output_dir, storageError, strerror(storageError));
        }
    }
    if (g_nhave < t->npieces) {
        int r = tr_swarm(t);
        if ((tr_stopped() || g_stopped) && g_nhave != t->npieces)
            return 1; /* stopped while seeding is not a stop: the download finished */
        if (r == 2 && g_nhave != t->npieces)
            return 2; /* no peers or no data for too long: keep the files, the caller may retry later */
        if (r || g_nhave != t->npieces) {
            if (!io_failed && !last_error[0])
                tr_fail("Torrent download did not complete." LOG_HINT);
            return -1;
        }
    }
    if (tr_finish_files(t))
        return -1;
    LOG("Download complete");
    tr_report(t, "Complete", 0);
    return 0;
}
int torrent_run(const char *metainfo, const char *destination, const torrent_callbacks *cb) {
    torrent_session s;
    memset(&s, 0, sizeof s);
    s.ctx_log_id = tr_session_next_id();
    torrent_session *previous = tr_session_current();
    tr_session_bind(&s);
    tr_init_locks();
    log_t0 = tr_now_ms();
    for (int i = 0; i < 3; i++)
        rids[i] = -1;
    callbacks = cb;
    opts = (torrent_options){1, 0, 0, MAX_CONN, 1, 1, 0, 0, 0, 10, 30}; /* upload, no limits, DHT, forwarding, plain first, no seeding */
    if (cb && cb->options) {
        opts = *cb->options;
        if (opts.max_conn < 1 || opts.max_conn > MAX_CONN)
            opts.max_conn = MAX_CONN;
        if (opts.encryption < 0 || opts.encryption > 3)
            opts.encryption = 0;
        if (opts.seed_mode < 0 || opts.seed_mode > 2 || !opts.seed_value || !opts.upload)
            opts.seed_mode = 0;
        if (!opts.no_peers_minutes)
            opts.no_peers_minutes = 10;
        if (!opts.stall_minutes)
            opts.stall_minutes = 30;
    }
    output_dir = destination;
    last_error[0] = 0;
    io_failed = 0;
    s.ctx_random_state = (unsigned)time(NULL) ^ (unsigned)(uintptr_t)cb ^ (unsigned)(uintptr_t)&s;
    if (!s.ctx_random_state)
        s.ctx_random_state = 0x4e554c4c;
    if (!cb || !destination || strlen(destination) > 700) {
        pthread_mutex_destroy(&st_lock);
        pthread_mutex_destroy(&time_lock);
        tr_session_bind(previous);
        return -1;
    }
    dns_cache = calloc(32, sizeof(dns_entry));
    if (!dns_cache) {
        tr_fail("Out of memory allocating DNS cache");
        goto early;
    }
    LOG("==== NULL_store 1.1 torrent_run pid=%d: %s -> %s", getpid(), metainfo ? metainfo : "(null)", destination);
    FILE *f = fopen(metainfo, "rb");
    if (!f) {
        tr_fail("Cannot read torrent file");
        goto early;
    }
    if (fseek(f, 0, SEEK_END)) {
        fclose(f);
        goto early;
    }
    long n = ftell(f);
    rewind(f);
    if (n <= 0 || n > MAX_META) {
        fclose(f);
        tr_fail("Torrent metadata exceeds size limit");
        goto early;
    }
    uint8_t *d = malloc(n);
    if (!d) {
        fclose(f);
        goto early;
    }
    size_t got = fread(d, 1, n, f);
    fclose(f);
    if (got != (size_t)n) {
        free(d);
        goto early;
    }
    if (tr_platform_open(rids)) {
        free(d);
        goto early;
    }
    memcpy(peer_id, "-PT0101-", 8);
    for (int i = 8; i < 20; i++)
        peer_id[i] = 'a' + tr_session_random() % 26;
    torrent_t t;
    memset(&t, 0, sizeof t);
    size_t dn = (size_t)n;
    int converted = 0;
    /* A magnet URI is replaced by the torrent metadata fetched from peers; anything else passes through. */
    int r = magnet_resolve(metainfo, &d, &dn, &converted);
    if (converted) {
        /* The magnet lookup aborts the resolvers on its way out; the transfer needs fresh ones. */
        tr_platform_close(rids);
        if (tr_platform_open(rids)) {
            tr_fail("Cannot restart torrent DNS resolver");
            r = -1;
        }
    }
    if (!r) {
        r = tr_load_torrent(&t, d, dn);
        if (r)
            LOG("Cannot load torrent: %s", last_error[0] ? last_error : "invalid metadata");
    }
    if (!r) {
        tr_resume_init(&t, metainfo);
        r = download(&t);
    }
    tr_free_torrent(&t);
    free(d);
    tr_platform_close(rids);
    if ((tr_stopped() && r != 0) || r == 1) { /* a stop that ends seeding is not a stop: the download is complete */
        LOG("Torrent stopped by request");
        tr_log_close();
        r = 1;
        goto finish;
    }
    if (r < 0 || r == 2) {
        LOG(r == 2 ? "Torrent gave up waiting: %s" : "Torrent failed: %s", *last_error ? last_error : "Torrent failed");
        if (cb->error)
            cb->error(cb->user, *last_error ? last_error : "Torrent failed");
    }
    tr_log_close();
    goto finish;
early:
    LOG("Cannot load torrent: %s", *last_error ? last_error : "unknown error");
    tr_log_close();
    if (cb && cb->error)
        cb->error(cb->user, *last_error ? last_error : "Cannot load torrent");
    r = -1;
finish:
    free(dns_cache);
    pthread_mutex_destroy(&st_lock);
    pthread_mutex_destroy(&time_lock);
    tr_session_bind(previous);
    return r;
}
