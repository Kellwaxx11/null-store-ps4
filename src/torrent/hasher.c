// Piece verification and disk writes on a worker thread, so hashing never stalls the network loop.
//
// The network thread owns all torrent state. It hands the worker a finished piece's buffer (which nothing else
// touches until the result is collected), the worker hashes it and writes it to the files, and the network thread
// applies the outcome in tr_hasher_collect(). Checkpoints go through the same queue (checkpoint.c): jobs run in the order
// they were handed over, so a save is finished before a piece it covers can be released.
#include "internal.h"

typedef struct {
    uint32_t idx, len;
    const uint8_t *buf;
    checkpoint_t *save; // set for a checkpoint, NULL for a piece
} hash_job;

typedef struct {
    uint32_t idx;
    int status, err;
    checkpoint_t *save;
} hash_result;

typedef struct {
    pthread_mutex_t lock;
    pthread_cond_t wake;
    pthread_t thread;
    torrent_session *session;
    torrent_t *torrent;
    hash_job *jobs;
    hash_result *results;
    int capacity, njobs, nresults;
    int outstanding; // pieces submitted and not yet collected
    int saving;      // a checkpoint is queued or running; network thread only
    int quit;
} hasher_t;

#define HASHER ((hasher_t *)piece_hasher)

static void *hasher_thread(void *arg) {
    hasher_t *h = arg;
    tr_session_bind(h->session);
    for (;;) {
        pthread_mutex_lock(&h->lock);
        while (!h->njobs && !h->quit)
            pthread_cond_wait(&h->wake, &h->lock);
        if (!h->njobs) {
            pthread_mutex_unlock(&h->lock);
            return NULL;
        }
        hash_job job = h->jobs[0];
        memmove(h->jobs, h->jobs + 1, (size_t)(--h->njobs) * sizeof *h->jobs);
        int quit = h->quit;
        pthread_mutex_unlock(&h->lock);

        hash_result r = {job.idx, 0, 0, job.save};
        if (!job.save)
            r.status = tr_piece_store(h->torrent, job.idx, job.buf, job.len, &r.err);
        else if (!quit) { // the final save follows when the torrent stops
            tr_checkpoint_store(h->torrent, job.save);
            r.status = 1;
        }

        pthread_mutex_lock(&h->lock);
        h->results[h->nresults++] = r;
        pthread_mutex_unlock(&h->lock);
    }
}

int tr_hasher_start(torrent_t *t) {
    hasher_t *h = calloc(1, sizeof *h);
    if (!h)
        return -1;
    h->capacity = act_cap + 1; // every active piece and one checkpoint
    h->jobs = calloc((size_t)h->capacity, sizeof *h->jobs);
    h->results = calloc((size_t)h->capacity, sizeof *h->results);
    h->session = tr_session_current();
    h->torrent = t;
    pthread_mutex_init(&h->lock, NULL);
    pthread_cond_init(&h->wake, NULL);
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 256 * 1024);
    int e = h->jobs && h->results ? pthread_create(&h->thread, &attr, hasher_thread, h) : ENOMEM;
    pthread_attr_destroy(&attr);
    if (e) {
        LOG("Piece hashing stays on the network thread: cannot start worker (" EFMT ")", EARG(e));
        free(h->jobs);
        free(h->results);
        free(h);
        return -1;
    }
    piece_hasher = h;
    return 0;
}

int tr_hasher_submit(torrent_t *t, int a) {
    (void)t;
    hasher_t *h = HASHER;
    if (!h)
        return 0;
    active_t *p = &act[a];
    pthread_mutex_lock(&h->lock);
    if (h->njobs >= h->capacity) {
        pthread_mutex_unlock(&h->lock);
        return 0;
    }
    h->jobs[h->njobs++] = (hash_job){p->idx, p->len, p->buf, NULL};
    h->outstanding++;
    pthread_cond_signal(&h->wake);
    pthread_mutex_unlock(&h->lock);
    p->verifying = 1;
    return 1;
}

// Hands a checkpoint to the worker, which then owns it until it is collected. 0: there is no worker to take it.
int tr_hasher_save(checkpoint_t *cp) {
    hasher_t *h = HASHER;
    if (!h)
        return 0;
    pthread_mutex_lock(&h->lock);
    h->jobs[h->njobs++] = (hash_job){0, 0, NULL, cp}; // one at a time, so its place is always free
    pthread_cond_signal(&h->wake);
    pthread_mutex_unlock(&h->lock);
    h->saving = 1;
    return 1;
}

int tr_hasher_saving(void) {
    hasher_t *h = HASHER;
    return h && h->saving;
}

int tr_hasher_pending(void) {
    hasher_t *h = HASHER;
    if (!h)
        return 0;
    pthread_mutex_lock(&h->lock);
    int n = h->outstanding;
    pthread_mutex_unlock(&h->lock);
    return n > 0;
}

void tr_hasher_collect(torrent_t *t, int64_t now) {
    hasher_t *h = HASHER;
    if (!h)
        return;
    for (;;) {
        pthread_mutex_lock(&h->lock);
        if (!h->nresults) {
            pthread_mutex_unlock(&h->lock);
            return;
        }
        hash_result r = h->results[0];
        memmove(h->results, h->results + 1, (size_t)(--h->nresults) * sizeof *h->results);
        if (!r.save)
            h->outstanding--;
        pthread_mutex_unlock(&h->lock);
        if (r.save) {
            h->saving = 0;
            tr_checkpoint_apply(t, r.save, r.status);
            continue;
        }
        int a = tr_act_find(r.idx);
        if (a < 0)
            continue;
        act[a].verifying = 0;
        tr_piece_result(t, a, r.status, r.err, now);
    }
}

void tr_hasher_stop(torrent_t *t, int64_t now) {
    hasher_t *h = HASHER;
    if (!h)
        return;
    pthread_mutex_lock(&h->lock);
    h->quit = 1;
    pthread_cond_broadcast(&h->wake);
    pthread_mutex_unlock(&h->lock);
    pthread_join(h->thread, NULL); // finishes the queued pieces so downloaded data is not thrown away
    tr_hasher_collect(t, now);
    piece_hasher = NULL;
    pthread_mutex_destroy(&h->lock);
    pthread_cond_destroy(&h->wake);
    free(h->jobs);
    free(h->results);
    free(h);
}
