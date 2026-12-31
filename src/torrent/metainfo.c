// Torrent metainfo loading and preview.
#include "internal.h"

/* ---------------- torrent model ---------------- */

static int preview_scrape_url(const B *tracker, const uint8_t hash[20], char url[512]) {
    if (!tracker || tracker->t != 's' || tracker->n >= 360)
        return 0;
    char announce[360];
    memcpy(announce, tracker->s, tracker->n);
    announce[tracker->n] = 0;
    if (strlen(announce) != tracker->n || strpbrk(announce, "?# \t\r\n\\"))
        return 0;
    const char *host = !strncmp(announce, "https://", 8)  ? announce + 8
                       : !strncmp(announce, "http://", 7) ? announce + 7
                                                          : NULL;
    const char *path = host ? strchr(host, '/') : NULL;
    if (!path || strcmp(path, "/announce"))
        return 0;
    // Keep automatic previews confined to known public services. Do not query
    // private trackers or send passkeys, local addresses, or custom paths.
    const char *publicTrackers[] = {"tracker.opentrackr.org", "tracker.opentrackr.org:1337", "tracker.torrent.eu.org",
                                    "open.stealth.si", "open.stealth.si:80"};
    int allowed = 0;
    for (size_t i = 0; i < sizeof(publicTrackers) / sizeof(*publicTrackers); ++i)
        if ((size_t)(path - host) == strlen(publicTrackers[i]) && !memcmp(host, publicTrackers[i], path - host))
            allowed = 1;
    if (!allowed)
        return 0;
    char encoded[61];
    for (size_t i = 0; i < 20; i++)
        snprintf(encoded + i * 3, 4, "%%%02X", hash[i]);
    snprintf(url, 512, "%.*s/scrape?info_hash=%s", (int)(path - announce), announce, encoded);
    return 1;
}
int torrent_swarm_preview(const unsigned char *data, size_t length, torrent_preview_fetch fetch, void *user, int *seeds,
                          int *leeches) {
    if (!data || !length || !fetch || !seeds || !leeches)
        return 0;
    const uint8_t *cursor = data;
    B *root = tr_bparse(&cursor, data + length, 0), *info = tr_bget(root, "info");
    B *privateFlag = tr_bget(info, "private");
    char url[512] = {0};
    uint8_t hash[20];
    if (cursor == data + length && info && info->t == 'd' && !privateFlag) {
        tr_sha1(info->st, info->en - info->st, hash);
        if (!preview_scrape_url(tr_bget(root, "announce"), hash, url)) {
            B *tiers = tr_bget(root, "announce-list");
            if (tiers && tiers->t == 'l')
                for (size_t i = 0; i < tiers->cnt && !url[0]; ++i) {
                    B *tier = tiers->v[i];
                    if (tier->t == 'l')
                        for (size_t j = 0; j < tier->cnt && !url[0]; ++j)
                            preview_scrape_url(tier->v[j], hash, url);
                }
        }
    }
    tr_bfree(root);
    if (!url[0])
        return 0;
    size_t count = 0;
    uint8_t *body = fetch(user, url, &count);
    if (!body || !count || count > 256 * 1024) {
        free(body);
        return 0;
    }
    cursor = body;
    B *reply = tr_bparse(&cursor, body + count, 0), *files = tr_bget(reply, "files"), *entry = NULL;
    if (cursor == body + count && files && files->t == 'd')
        for (size_t i = 0; i + 1 < files->cnt; i += 2) {
            B *key = files->v[i];
            if (key->t == 's' && key->n == 20 && !memcmp(key->s, hash, 20)) {
                entry = files->v[i + 1];
                break;
            }
        }
    const B *complete = tr_bget(entry, "complete"), *incomplete = tr_bget(entry, "incomplete");
    int valid = complete && incomplete && complete->t == 'i' && incomplete->t == 'i' && complete->i >= 0 &&
                complete->i <= 999999999 && incomplete->i >= 0 && incomplete->i <= 999999999;
    if (valid) {
        *seeds = (int)complete->i;
        *leeches = (int)incomplete->i;
    }
    tr_bfree(reply);
    free(body);
    return valid;
}
uint64_t torrent_metadata_size(const unsigned char *data, size_t length) {
    if (!data || !length)
        return 0;
    const uint8_t *cursor = data;
    B *root = tr_bparse(&cursor, data + length, 0);
    B *info = tr_bget(root, "info");
    B *single = tr_bget(info, "length"), *files = tr_bget(info, "files");
    B *pieceLength = tr_bget(info, "piece length"), *pieces = tr_bget(info, "pieces");
    uint64_t total = 0;
    if (cursor != data + length || !info || info->t != 'd' || (!!single == !!files) || !pieceLength ||
        pieceLength->t != 'i' || pieceLength->i <= 0 || !pieces || pieces->t != 's' || !pieces->n || pieces->n % 20)
        goto done;
    if (files && (files->t != 'l' || !files->cnt || files->cnt > 8192))
        goto done;
    for (size_t i = 0; i < (files ? files->cnt : 1); i++) {
        B *size = files ? tr_bget(files->v[i], "length") : single;
        if (!size || size->t != 'i' || size->i < 0 || (uint64_t)size->i > (1ULL << 43) - total) {
            total = 0;
            goto done;
        }
        total += (uint64_t)size->i;
    }
    if (total && (total - 1) / (uint64_t)pieceLength->i + 1 != pieces->n / 20)
        total = 0;
done:
    tr_bfree(root);
    return total;
}
int torrent_identity(const unsigned char *data, size_t length, char out[41]) {
    const uint8_t *p = data;
    B *root = tr_bparse(&p, data + length, 0);
    B *info = tr_bget(root, "info");
    if (!root || p != data + length || !info || info->t != 'd') {
        tr_bfree(root);
        return -1;
    }
    uint8_t hash[20];
    tr_sha1(info->st, info->en - info->st, hash);
    for (int i = 0; i < 20; i++)
        sprintf(out + i * 2, "%02x", hash[i]);
    out[40] = 0;
    tr_bfree(root);
    return 0;
}
int tr_mkpath(const char *path) {
    char tmp[1100];
    if (!path || !*path || strlen(path) >= sizeof tmp) {
        tr_fail("Download directory path is empty or too long");
        return -1;
    }
    strcpy(tmp, path);
    for (char *p = tmp + 1;; p++)
        if (*p == '/' || !*p) {
            char c = *p;
            *p = 0;
            struct stat st;
            if (portalPathInfo(tmp, &st) == 0) {
                if (!S_ISDIR(st.st_mode)) {
                    snprintf(last_error, sizeof last_error, "Download path is not a directory: %.170s", tmp);
                    return -1;
                }
            } else if (errno != ENOENT) {
                int code = errno;
                snprintf(last_error, sizeof last_error, "Cannot inspect directory %.140s: %s (%d)", tmp, strerror(code),
                         code);
                return -1;
            } else if (mkdir(tmp, 0777) && (errno != EEXIST || portalPathInfo(tmp, &st) || !S_ISDIR(st.st_mode))) {
                int code = errno;
                snprintf(last_error, sizeof last_error, "Cannot create directory %.140s: %s (%d)", tmp, strerror(code),
                         code);
                return -1;
            }
            *p = c;
            if (!c)
                break;
        }
    return 0;
}
int tr_component(char *out, size_t cap, B *b) {
    if (!b || b->t != 's' || !b->n || b->n >= cap)
        return -1;
    for (size_t i = 0; i < b->n; i++)
        if (b->s[i] < 32 || b->s[i] == '/' || b->s[i] == '\\' || b->s[i] == ':')
            return -1;
    memcpy(out, b->s, b->n);
    out[b->n] = 0;
    if (!strcmp(out, ".") || !strcmp(out, ".."))
        return -1;
    return 0;
}
static int add_tracker(torrent_t *t, const uint8_t *s, size_t n) {
    if (!n || n > 1800 || memchr(s, 0, n) || t->ntrackers >= 64)
        return 0;
    char *u = malloc(n + 1);
    if (!u)
        return -1;
    memcpy(u, s, n);
    u[n] = 0;
    if (strncmp(u, "http://", 7) && strncmp(u, "https://", 8) && strncmp(u, "udp://", 6)) {
        free(u);
        return 0;
    }
    for (size_t i = 0; i < t->ntrackers; i++)
        if (!strcmp(u, t->trackers[i])) {
            free(u);
            return 0;
        }
    char **v = realloc(t->trackers, (t->ntrackers + 1) * sizeof *v);
    if (!v) {
        free(u);
        return -1;
    }
    t->trackers = v;
    t->trackers[t->ntrackers++] = u;
    return 0;
}
void tr_free_torrent(torrent_t *t) {
    for (size_t i = 0; i < t->nfiles; i++)
        if (t->files[i].fd >= 0)
            close(t->files[i].fd);
    for (size_t i = 0; i < t->ntrackers; i++)
        free(t->trackers[i]);
    free(t->trackers);
    free(t->files);
    free(t->have);
    free(t->unproven);
    tr_resume_free(t->resume);
    tr_bfree(t->root);
    memset(t, 0, sizeof *t);
}
static int parse_torrent(torrent_t *t, const uint8_t *data, size_t len, const char *directory) {
    memset(t, 0, sizeof *t);
    const uint8_t *p = data;
    t->root = tr_bparse(&p, data + len, 0);
    B *info = tr_bget(t->root, "info");
    if (!info || info->t != 'd' || p != data + len) {
        tr_fail("Invalid torrent metadata");
        return -1;
    }
    B *nm = tr_bget(info, "name"), *pl = tr_bget(info, "piece length"), *pcs = tr_bget(info, "pieces"),
      *fl = tr_bget(info, "files"), *ln = tr_bget(info, "length");
    if (tr_component(t->name, sizeof t->name, nm) || !pl || pl->t != 'i' || pl->i < 1 || pl->i > 32 * 1024 * 1024 ||
        !pcs || pcs->t != 's' || !pcs->n || pcs->n % 20 || ((fl != NULL) == (ln != NULL))) {
        tr_fail("Unsupported or invalid torrent (BitTorrent v1 required)");
        return -1;
    }
    t->plen = pl->i;
    t->hashes = pcs->s;
    t->npieces = pcs->n / 20;
    tr_sha1(info->st, info->en - info->st, t->ihash);
    if (fl && (fl->t != 'l' || !fl->cnt || fl->cnt > 8192)) {
        tr_fail("Invalid torrent file list");
        return -1;
    }
    t->nfiles = fl ? fl->cnt : 1;
    t->files = calloc(t->nfiles, sizeof *t->files);
    if (!t->files) {
        t->nfiles = 0;
        return -1;
    }
    for (size_t i = 0; i < t->nfiles; i++)
        t->files[i].fd = -1;
    for (size_t i = 0; i < t->nfiles; i++) {
        tfile_t *f = &t->files[i];
        B *length = fl ? tr_bget(fl->v[i], "length") : ln;
        if (!length || length->t != 'i' || length->i < 0 || length->i > (1LL << 43) ||
            t->total > (1ULL << 43) - (uint64_t)length->i) {
            tr_fail("Invalid torrent file size");
            return -1;
        }
        int pos = snprintf(f->path, sizeof f->path, "%s/%s", directory, t->name);
        if (pos < 0 || (size_t)pos >= sizeof f->path)
            return -1;
        if (fl) {
            B *path = tr_bget(fl->v[i], "path");
            if (!path || path->t != 'l' || !path->cnt) {
                tr_fail("Invalid torrent path");
                return -1;
            }
            for (size_t j = 0; j < path->cnt; j++) {
                char part[256];
                if (tr_component(part, sizeof part, path->v[j])) {
                    tr_fail("Unsafe torrent path rejected");
                    return -1;
                }
                size_t need = strlen(part) + 1;
                if ((size_t)pos + need >= sizeof f->path) {
                    tr_fail("Torrent path too long");
                    return -1;
                }
                f->path[pos++] = '/';
                strcpy(f->path + pos, part);
                pos += strlen(part);
            }
        }
        for (size_t j = 0; j < i; j++)
            if (!strcmp(f->path, t->files[j].path)) {
                tr_fail("Duplicate torrent file path");
                return -1;
            }
        f->off = t->total;
        f->len = length->i;
        t->total += f->len;
    }
    if (!t->total || t->npieces != (t->total + t->plen - 1) / t->plen) {
        tr_fail("Piece hashes do not match torrent size");
        return -1;
    }
    return 0;
}

int torrent_list_files(const unsigned char*data,size_t length,torrent_file_visitor visit,void*user) {
    torrent_session context = {0}, *previous = tr_session_current();
    tr_session_bind(&context);
    torrent_t torrent;
    int result = parse_torrent(&torrent, data, length, "");
    for (size_t i = 0; !result && i < torrent.nfiles; ++i)
        result = visit(user, torrent.files[i].path + 1, torrent.files[i].len);
    tr_free_torrent(&torrent);
    tr_session_bind(previous);
    return result;
}

int torrent_verify_files(const unsigned char *data, size_t length, torrent_file_open open_file,
                         torrent_bad_range bad_range, void *user, const torrent_callbacks *cb) {
    torrent_session context = {0}, *previous = tr_session_current();
    tr_session_bind(&context);
    torrent_t torrent;
    int result = parse_torrent(&torrent, data, length, "");
    tr_session_bind(previous);
    const size_t chunk = 256 * 1024;
    uint8_t *buffer = result ? NULL : malloc(chunk);
    if (!buffer) {
        tr_free_torrent(&torrent);
        return -1;
    }

    size_t file = 0;
    int fd = -1, mismatch = 0;
    uint64_t offset = 0;
    unsigned last_percent = 101;
    for (uint32_t piece = 0; piece < torrent.npieces && !result; ++piece) {
        sha1_t hash;
        sha1_init(&hash);
        size_t first_file = file;
        uint64_t first_byte = offset;
        uint64_t end = offset + tr_piece_len(&torrent, piece);
        while (offset < end && !result) {
            if (cb->stopped && cb->stopped(cb->user)) {
                result = 1;
                break;
            }
            tfile_t *part = &torrent.files[file];
            if (offset == part->off + part->len) {
                if (fd >= 0)
                    close(fd);
                fd = -1;
                ++file;
                continue;
            }
            if (fd < 0) {
                struct stat info;
                fd = open_file(user, part->path + 1);
                if (fd < 0 || portalDescriptorInfo(fd, &info) || !S_ISREG(info.st_mode) || info.st_size < 0 ||
                    (uint64_t)info.st_size != part->len) {
                    result = -1;
                    break;
                }
            }
            uint64_t left = part->off + part->len - offset;
            if (left > end - offset)
                left = end - offset;
            size_t count = left < chunk ? (size_t)left : chunk;
            ssize_t got = pread(fd, buffer, count, (off_t)(offset - part->off));
            if (got < 0 && errno == EINTR)
                continue;
            if (got <= 0) {
                result = -1;
                break;
            }
            sha1_update(&hash, buffer, (size_t)got);
            offset += (uint64_t)got;
        }
        if (result)
            break;
        uint8_t digest[20];
        sha1_final(&hash, digest);
        if (memcmp(digest, torrent.hashes + 20 * (size_t)piece, sizeof digest)) {
            mismatch = 1;
            for (size_t i = first_file; i <= file && first_byte < end; ++i) {
                tfile_t *part = &torrent.files[i];
                uint64_t limit = part->off + part->len < end ? part->off + part->len : end;
                if (first_byte < limit)
                    bad_range(user, part->path + 1, first_byte - part->off, limit - first_byte);
                first_byte = limit;
            }
        }
        unsigned percent = (unsigned)(offset * 100 / torrent.total);
        if (cb->progress && percent != last_percent) {
            char phase[64];
            snprintf(phase, sizeof phase, "Verifying download: %u%%", percent);
            cb->progress(cb->user, phase, torrent.total, torrent.total, 0);
            last_percent = percent;
        }
    }
    if (fd >= 0)
        close(fd);
    free(buffer);
    tr_free_torrent(&torrent);
    return result ? result : mismatch ? 2 : 0;
}

int tr_load_torrent(torrent_t *t, const uint8_t *data, size_t len) {
    if (parse_torrent(t, data, len, output_dir)) return -1;
    B *info = tr_bget(t->root, "info");
    B *an = tr_bget(t->root, "announce");
    if (an && an->t == 's' && add_tracker(t, an->s, an->n))
        return -1;
    B *al = tr_bget(t->root, "announce-list");
    if (al && al->t == 'l')
        for (size_t i = 0; i < al->cnt; i++)
            if (al->v[i]->t == 'l')
                for (size_t j = 0; j < al->v[i]->cnt; j++) {
                    B *v = al->v[i]->v[j];
                    if (v->t == 's' && add_tracker(t, v->s, v->n))
                        return -1;
                }
    B *private_flag = tr_bget(info, "private");
    if (!t->ntrackers && private_flag && private_flag->t == 'i' && private_flag->i == 1) {
        tr_fail("Private torrent has no supported trackers");
        return -1;
    }
    t->have = calloc(t->npieces, 1);
    if (!t->have)
        return -1;
    if (!opts.seed_only && tr_mkpath(output_dir))
        return -1;
    for (size_t i = 0; i < t->nfiles; i++) {
        char dir[1100];
        strcpy(dir, t->files[i].path);
        char *sl = strrchr(dir, '/');
        *sl = 0;
        if (!opts.seed_only && tr_mkpath(dir))
            return -1;
        int flags = opts.seed_only ? O_RDONLY : O_RDWR | O_CREAT;
#ifdef O_NOFOLLOW
        flags |= O_NOFOLLOW;
#endif
        t->files[i].fd = open(t->files[i].path, flags, 0666);
        struct stat st;
        if (t->files[i].fd < 0 || portalDescriptorInfo(t->files[i].fd, &st) || !S_ISREG(st.st_mode)) {
            tr_fail(opts.seed_only ? TORRENT_SEED_DAMAGED : "Cannot open download file");
            return -1;
        }
        t->files[i].on_disk = (uint64_t)st.st_size;
        if (opts.seed_only && (uint64_t)st.st_size != t->files[i].len) {
            tr_fail(TORRENT_SEED_DAMAGED);
            return -1;
        }
    }
    return 0;
}
