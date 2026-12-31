// Partial-piece checkpoints and peer history.
//
// A drive can take seconds, sometimes a minute, to flush. The network thread therefore only takes a snapshot; the
// hasher thread writes and flushes it (tr_hasher_save), and the network thread notes the outcome. Pieces and saves pass
// through the hasher in order, so the buffers a snapshot points into outlive its save.
#include "internal.h"

// Time between saves: a multiple of what the last one took, within these limits.
#define SAVE_REST 20
#define SAVE_MIN_MS 5000
#define SAVE_MAX_MS 60000

typedef struct {
    uint32_t piece, block, len;
    int saved; // already in the file, with its hash known
    const uint8_t *data;
    uint8_t hash[20];
} saved_block;
struct checkpoint {
    saved_block *blocks;
    resume_block *index;
    uint8_t *have;
    uint32_t nblocks, npeers, nhave;
    uint64_t bytes, received; // partial bytes, and stats.blocks when it was taken
    resume_peer peers[RESUME_PEERS];
    int written, published, err;
    int64_t started, write_ms, flush_ms, index_ms;
};

static int saved_block_order(const void *a, const void *b) {
    const saved_block *x = a, *y = b;
    if (x->piece != y->piece)
        return x->piece < y->piece ? -1 : 1;
    return x->block < y->block ? -1 : x->block > y->block;
}
int tr_checkpoint_restore(torrent_t *t) {
    resume_state *r = t->resume;
    if (!r || !r->valid)
        return 0;
    unsigned restored = 0, rejected = 0, surplus = 0;
    uint64_t bytes = 0;
    uint8_t hash[20];
    for (uint32_t i = 0; i < r->nblocks && !tr_stopped(); i++) {
        resume_block *b = &r->blocks[i];
        if (t->have[b->piece])
            continue;
        int a = tr_act_find(b->piece);
        if (a < 0 && nact >= act_cap) { // saved while fewer torrents shared the piece buffers
            surplus++;
            continue;
        }
        if (a < 0)
            a = tr_act_new(t, b->piece);
        if (a < 0) {
            tr_fail("Out of memory restoring saved blocks");
            return -1;
        }
        active_t *p = &act[a];
        uint32_t n = blen(p, b->block), off = b->block * BLOCK;
        if (tr_io_range(t, (uint64_t)b->piece * t->plen + off, p->buf + off, n, 0)) {
            rejected++;
            continue;
        }
        tr_sha1(p->buf + off, n, hash);
        if (memcmp(hash, b->hash, 20)) {
            rejected++;
            continue;
        }
        memcpy(p->sum[b->block], hash, 20);
        p->got[b->block] = p->saved[b->block] = 1;
        p->ngot++;
        restored++;
        bytes += n;
    }
    if (tr_stopped()) {
        LOG("Partial restore interrupted; previous checkpoint retained");
        return -1;
    }
    for (int a = nact - 1; a >= 0; a--) {
        if (act[a].ngot == act[a].nblocks)
            tr_piece_done(t, a, tr_now_ms());
        else if (!act[a].ngot)
            tr_act_free(a);
    }
    LOG("Partial resume: %u blocks / %llu bytes restored, %u missing or corrupt blocks discarded", restored,
        (unsigned long long)bytes, rejected);
    if (surplus)
        LOG("Partial resume: %u blocks left out, no piece buffer free for them now", surplus);
    r->nblocks = 0;
    uint32_t wall = (uint32_t)time(NULL);
    int64_t now = tr_now_ms();
    unsigned useful = 0, cooling = 0, expired = 0;
    for (uint32_t i = 0; i < r->npeers; i++) {
        resume_peer *p = &r->peers[i];
        uint32_t ttl = p->worked ? 7u * 86400 : 86400;
        if (!p->seen || p->seen > (uint64_t)wall + 300 || (wall > p->seen && wall - p->seen > ttl) ||
            !tr_valid_peer(p->ip, p->port)) {
            expired++;
            continue;
        }
        tr_add_candidate(p->ip, p->port, SRC_CACHE);
        pthread_mutex_lock(&st_lock);
        for (size_t j = 0; j < ncands; j++)
            if (cands[j].ip == p->ip && cands[j].port == p->port) {
                cand_t *c = &cands[j];
                c->worked = p->worked;
                c->fails = p->fails;
                c->seen = p->seen;
                uint32_t wait = p->retry > wall ? p->retry - wall : 0;
                if (wait > 600)
                    wait = 600;
                c->retry_at = now + (int64_t)wait * 1000;
                if (p->banned && wait)
                    c->state = C_BANNED;
                if (wait)
                    cooling++;
                else if (c->worked)
                    useful++;
                break;
            }
        pthread_mutex_unlock(&st_lock);
    }
    LOG("Peer resume: %u productive peers ready, %u cooling down, %u expired", useful, cooling, expired);
    return 0;
}
static void checkpoint_free(checkpoint_t *cp) {
    free(cp->blocks);
    free(cp->index);
    free(cp->have);
    free(cp);
}
static void checkpoint_failed(resume_state *r, int err) {
    if (!r->warned) {
        LOG("Resume checkpoint failed: %s; existing checkpoint retained", strerror(err));
        r->warned = 1;
    }
}

/* What a save has to write, without touching the disk. NULL when there is nothing to save or no memory for it. */
checkpoint_t *tr_checkpoint_take(torrent_t *t) {
    resume_state *r = t->resume;
    if (opts.seed_only) /* nothing changes on disk while sharing finished files */
        return NULL;
    if (!r || !r->path[0] || io_failed)
        return NULL;
    int64_t now = tr_now_ms();
    uint32_t count = 0, np = 0;
    for (int a = 0; a < nact; a++)
        if (!act[a].verifying) // complete and about to be written whole; as a partial piece it would invalidate the index
            count += act[a].ngot;
    checkpoint_t *cp = count <= RESUME_BLOCKS ? calloc(1, sizeof *cp) : NULL;
    if (cp) {
        cp->blocks = malloc((count + 1) * sizeof *cp->blocks);
        cp->index = malloc((count + 1) * sizeof *cp->index);
        cp->have = malloc(t->npieces);
    }
    if (!cp || !cp->blocks || !cp->index || !cp->have) {
        if (cp)
            checkpoint_free(cp);
        checkpoint_failed(r, count <= RESUME_BLOCKS ? ENOMEM : E2BIG);
        r->save_at = now + SAVE_MIN_MS;
        return NULL;
    }
    cp->started = now;
    cp->nhave = g_nhave;
    cp->received = stats.blocks;
    memcpy(cp->have, t->have, t->npieces);
    for (int a = 0; a < nact; a++) {
        active_t *p = &act[a];
        if (p->verifying)
            continue;
        for (uint32_t b = 0; b < p->nblocks && cp->nblocks < count; b++)
            if (p->got[b]) {
                saved_block *v = &cp->blocks[cp->nblocks++];
                *v = (saved_block){p->idx, b, blen(p, b), p->saved[b], p->buf + (size_t)b * BLOCK, {0}};
                if (v->saved)
                    memcpy(v->hash, p->sum[b], 20);
                cp->bytes += v->len;
            }
    }
    uint32_t wall = (uint32_t)time(NULL);
    pthread_mutex_lock(&st_lock);
    if (cands) {
        /* Keep productive endpoints first, then failed peers with their cooldowns,
           then untried endpoints, within this torrent's bounded peer history. */
        for (int pass = 0; pass < 3; pass++)
            for (size_t j = 0; j < ncands && np < RESUME_PEERS; j++) {
                cand_t *c = &cands[j];
                int group = c->worked ? 0 : (c->fails || c->state == C_BANNED ? 1 : 2);
                if (group != pass)
                    continue;
                if (c->seen && wall > c->seen && wall - c->seen > (c->worked ? 7u * 86400 : 86400))
                    continue;
                resume_peer *p = &cp->peers[np++];
                memset(p, 0, sizeof *p);
                p->ip = c->ip;
                p->port = c->port;
                p->seen = c->seen;
                p->fails = c->fails;
                p->worked = c->worked;
                p->banned = c->state == C_BANNED;
                int64_t wait = c->retry_at - now;
                if (p->banned)
                    wait = 600000;
                if (wait > 600000)
                    wait = 600000;
                if (wait > 0 && (!c->worked || c->fails || p->banned))
                    p->retry = wall + (uint32_t)((wait + 999) / 1000);
            }
    } else {
        np = r->npeers;
        memcpy(cp->peers, r->peers, np * sizeof *cp->peers);
    }
    pthread_mutex_unlock(&st_lock);
    cp->npeers = np;
    return cp;
}

/* All the disk work of a save. It reads the snapshot and the block buffers, never the state of the network thread. */
void tr_checkpoint_store(torrent_t *t, checkpoint_t *cp) {
    int64_t mark = tr_now_ms(), now;
    qsort(cp->blocks, cp->nblocks, sizeof *cp->blocks, saved_block_order);
    for (uint32_t i = 0; i < cp->nblocks;) {
        saved_block *first = &cp->blocks[i++];
        if (first->saved)
            continue;
        size_t n = first->len; // neighbouring blocks go out in one write
        while (i < cp->nblocks && !cp->blocks[i].saved && cp->blocks[i].piece == first->piece &&
               cp->blocks[i].block == cp->blocks[i - 1].block + 1)
            n += cp->blocks[i++].len;
        if (tr_io_range(t, (uint64_t)first->piece * t->plen + (uint64_t)first->block * BLOCK, (uint8_t *)first->data, n,
                        1)) {
            cp->err = errno;
            return;
        }
        for (saved_block *v = first; v < &cp->blocks[i]; v++)
            tr_sha1(v->data, v->len, v->hash);
    }
    for (uint32_t i = 0; i < cp->nblocks; i++) {
        cp->index[i].piece = cp->blocks[i].piece;
        cp->index[i].block = cp->blocks[i].block;
        memcpy(cp->index[i].hash, cp->blocks[i].hash, 20);
    }
    now = tr_now_ms();
    cp->write_ms = now - mark;
    mark = now;
    for (size_t i = 0; i < t->nfiles; i++)
        if (__atomic_exchange_n(&t->files[i].dirty, 0, __ATOMIC_ACQ_REL)) {
            if (fsync(t->files[i].fd)) {
                cp->err = errno;
                __atomic_store_n(&t->files[i].dirty, 1, __ATOMIC_RELEASE);
                io_failed = 1;
                tr_fail("Could not flush download checkpoint to disk");
                return;
            }
        }
    cp->written = 1;
    now = tr_now_ms();
    cp->flush_ms = now - mark;
    mark = now;
    if (tr_resume_publish(t, cp->have, cp->index, cp->nblocks, cp->peers, cp->npeers))
        cp->err = errno;
    else
        cp->published = 1;
    cp->index_ms = tr_now_ms() - mark;
}

/* Notes what a save achieved and sets the time of the next one. stored is 0 for a save that was given up unstarted. */
void tr_checkpoint_apply(torrent_t *t, checkpoint_t *cp, int stored) {
    resume_state *r = t->resume;
    if (stored) {
        if (cp->written)
            for (uint32_t i = 0; i < cp->nblocks; i++) {
                const saved_block *v = &cp->blocks[i];
                int a = v->saved ? -1 : tr_act_find(v->piece);
                if (a < 0 || !act[a].got[v->block])
                    continue;
                memcpy(act[a].sum[v->block], v->hash, 20);
                act[a].saved[v->block] = 1;
            }
        int64_t now = tr_now_ms(), spent = cp->write_ms + cp->flush_ms + cp->index_ms;
        // A drive that needs long for a save gets proportionally longer until the next one.
        int64_t wait = spent * SAVE_REST;
        r->save_at = now + (wait < SAVE_MIN_MS ? SAVE_MIN_MS : wait > SAVE_MAX_MS ? SAVE_MAX_MS : wait);
        if (cp->published) {
            memcpy(r->peers, cp->peers, cp->npeers * sizeof *cp->peers);
            r->npeers = cp->npeers;
            r->valid = 1;
            r->warned = 0;
            r->saved_at = now;
            r->saved_blocks = cp->received;
            r->saved_have = cp->nhave;
            LOG("Resume saved: %u verified pieces, %u partial blocks / %llu bytes, %u peers (%lldms: write %lld, flush "
                "%lld, index %lld)",
                cp->nhave, cp->nblocks, (unsigned long long)cp->bytes, cp->npeers, (long long)spent,
                (long long)cp->write_ms, (long long)cp->flush_ms, (long long)cp->index_ms);
        } else
            checkpoint_failed(r, cp->err);
    }
    checkpoint_free(cp);
}

/* Saves right here. Only while no transfer waits for this thread and no other save is running: at start and stop. */
void tr_checkpoint_save(torrent_t *t) {
    checkpoint_t *cp = tr_checkpoint_take(t);
    if (!cp)
        return;
    tr_checkpoint_store(t, cp);
    tr_checkpoint_apply(t, cp, 1);
}

/* Starts a save when it is due and there is something new to keep. */
void tr_checkpoint_request(torrent_t *t, int64_t now) {
    resume_state *r = t->resume;
    if (!r || now < r->save_at || tr_hasher_saving())
        return;
    if (r->saved_at && r->saved_blocks == stats.blocks && r->saved_have == g_nhave &&
        (g_nhave == t->npieces || now - r->saved_at < SAVE_MAX_MS)) // idle: only the known peers can have changed
        return;
    checkpoint_t *cp = tr_checkpoint_take(t);
    if (!cp || tr_hasher_save(cp))
        return;
    tr_checkpoint_store(t, cp); // no hasher thread
    tr_checkpoint_apply(t, cp, 1);
}
