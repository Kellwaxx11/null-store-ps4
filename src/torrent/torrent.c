// Public entry point.
#include "internal.h"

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
        if (tr_stopped() || g_stopped)
            return 1;
        if (r || g_nhave != t->npieces) {
            if (!io_failed && !last_error[0])
                tr_fail("Torrent download did not complete." LOG_HINT);
            return -1;
        }
    }
    for (size_t i = 0; i < t->nfiles; i++) {
        if (ftruncate(t->files[i].fd, t->files[i].len) || fsync(t->files[i].fd)) {
            tr_fail("Could not flush completed files to disk");
            return -1;
        }
    }
    tr_checkpoint_save(t, 1);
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
#ifndef PORTAL_HOST
    int pool = sceNetPoolCreate("NULL_store Torrent", 256 * 1024, 0);
    if (pool < 0) {
        free(d);
        tr_fail("Cannot allocate torrent network pool");
        goto early;
    }
    for (int i = 0; i < 3; i++) {
        rids[i] = sceNetResolverCreate("NULL_store Torrent", pool, 0);
        if (rids[i] < 0) {
            LOG("sceNetResolverCreate failed: 0x%08x", (unsigned)rids[i]);
            for (int j = 0; j < i; j++)
                sceNetResolverDestroy(rids[j]);
            for (int j = 0; j < 3; j++)
                rids[j] = -1;
            sceNetPoolDestroy(pool);
            free(d);
            tr_fail("Cannot start torrent DNS resolver");
            goto early;
        }
    }
#endif
    memcpy(peer_id, "-PT0101-", 8);
    for (int i = 8; i < 20; i++)
        peer_id[i] = 'a' + tr_session_random() % 26;
    torrent_t t;
    int r = tr_load_torrent(&t, d, n);
    if (r)
        LOG("Cannot load torrent: %s", last_error[0] ? last_error : "invalid metadata");
    if (!r) {
        tr_resume_init(&t, metainfo);
        r = download(&t);
    }
    tr_free_torrent(&t);
    free(d);
#ifndef PORTAL_HOST
    for (int i = 0; i < 3; i++) {
        if (rids[i] >= 0)
            sceNetResolverDestroy(rids[i]);
        rids[i] = -1;
    }
    sceNetPoolDestroy(pool);
#endif
    if (tr_stopped() || r == 1) {
        LOG("Torrent stopped by request");
        tr_log_close();
        r = 1;
        goto finish;
    }
    if (r < 0) {
        LOG("Torrent failed: %s", *last_error ? last_error : "Torrent failed");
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
