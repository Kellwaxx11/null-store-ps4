// Piece and block selection.
#include "internal.h"

int tr_act_find(uint32_t idx) {
    if (!act_flag[idx])
        return -1;
    for (int a = 0; a < nact; a++)
        if (act[a].idx == idx)
            return a;
    return -1;
}

void tr_req_drop(conn_t *c, int i, int cancel) {
    preq_t r = c->rq[i];
    int a = tr_act_find(r.piece);
    if (a >= 0) {
        uint32_t b = r.off / BLOCK;
        if (b < act[a].nblocks && act[a].rq[b])
            act[a].rq[b]--;
    }
    if (cancel)
        tr_msg3(c, 8, 3, r.piece, r.off, r.len);
    c->rq[i] = c->rq[--c->nrq];
}
// The peer had long enough for this request. It may be unable to read that one piece, so its next request goes to
// another piece. One that has no data yet also gives up its buffer, which the next piece may need.
void tr_req_expire(conn_t *c, int i) {
    uint32_t idx = c->rq[i].piece;
    tr_req_drop(c, i, 1);
    c->unserved[idx >> 3] |= 0x80 >> (idx & 7);
    c->has_unserved = 1;
    int a = tr_act_find(idx);
    if (a < 0 || act[a].ngot || act[a].verifying)
        return;
    for (uint32_t b = 0; b < act[a].nblocks; b++)
        if (act[a].rq[b])
            return;
    tr_act_free(a);
}
// Whether to ask this peer for the piece: it has it, and did not leave an earlier request for it unanswered.
static int serves(const conn_t *c, uint32_t idx) {
    return bit(c->bf, idx) && !bit(c->unserved, idx);
}
int tr_act_new(torrent_t *t, uint32_t idx) {
    if (nact >= act_cap)
        return -1;
    active_t *p = &act[nact];
    memset(p, 0, sizeof *p);
    p->idx = idx;
    p->len = tr_piece_len(t, idx);
    p->nblocks = (p->len + BLOCK - 1) / BLOCK;
    p->buf = malloc(p->len);
    p->got = calloc(p->nblocks, 1);
    p->rq = calloc(p->nblocks, 1);
    p->saved = calloc(p->nblocks, 1);
    p->sum = malloc(p->nblocks * sizeof *p->sum);
    p->from = malloc(p->nblocks * sizeof(int));
    if (!p->buf || !p->got || !p->rq || !p->saved || !p->sum || !p->from) {
        free(p->buf);
        free(p->got);
        free(p->rq);
        free(p->saved);
        free(p->sum);
        free(p->from);
        LOG("Out of memory for piece buffer (%u bytes)", p->len);
        return -1;
    }
    for (uint32_t b = 0; b < p->nblocks; b++)
        p->from[b] = -1;
    act_flag[idx] = 1;
    return nact++;
}
void tr_act_free(int a) {
    active_t *p = &act[a];
    act_flag[p->idx] = 0;
    free(p->buf);
    free(p->got);
    free(p->rq);
    free(p->saved);
    free(p->sum);
    free(p->from);
    memmove(&act[a], &act[a + 1], (size_t)(nact - a - 1) * sizeof *act);
    nact--;
}

static int conn_has_req(conn_t *c, uint32_t idx, uint32_t off) {
    for (int i = 0; i < c->nrq; i++)
        if (c->rq[i].piece == idx && c->rq[i].off == off)
            return 1;
    return 0;
}
/* The window is full and every block in it is asked for, so one slow peer would hold up all the others until its requests
   time out. Ask this peer too for the block that has waited longest, unless it is late itself; whoever sends the block
   first ends the other request. */
#define LATE_REQUEST_MS 5000
#define QUIET_PEER_MS 1500
static int pick_late(conn_t *c, int64_t now, uint32_t *idx, uint32_t *off, uint32_t *len) {
    const preq_t *late = NULL;
    conn_t *owner = NULL;
    int slot = -1;
    if (c->snubbed)
        return 0;
    for (int i = 0; i < c->nrq; i++)
        if (now - c->rq[i].sent >= LATE_REQUEST_MS)
            return 0;
    for (int k = 0; k < MAX_CONN; k++) {
        conn_t *o = &conns[k];
        if (o == c || o->state != PS_ACTIVE || o->dead)
            continue;
        // A proven sender has run out of work. Don't wait for a whole slow queue
        // if its owner hasn't delivered even a single block in that time.
        int quiet = c->got && now - o->last_block >= QUIET_PEER_MS;
        int wait = quiet ? QUIET_PEER_MS : LATE_REQUEST_MS;
        for (int i = 0; i < o->nrq; i++) {
            const preq_t *r = &o->rq[i];
            if (now - r->sent < wait || (late && r->sent >= late->sent) || !serves(c, r->piece))
                continue;
            int a = tr_act_find(r->piece);
            if (a < 0 || act[a].got[r->off / BLOCK] || act[a].rq[r->off / BLOCK] > 1)
                continue;
            late = r;
            owner = o;
            slot = a;
        }
    }
    if (!late)
        return 0;
    stats.late_requests++;
    // Keep just one probe outstanding after the rescue. A valid block restores the window.
    if (now - owner->last_block >= QUIET_PEER_MS)
        owner->snubbed = 1;
    *idx = late->piece;
    *off = late->off;
    *len = late->len;
    act[slot].rq[late->off / BLOCK]++;
    return 1;
}
static int pick(torrent_t *t, conn_t *c, int64_t now, uint32_t *idx, uint32_t *off, uint32_t *len) {
    for (int a = 0; a < nact; a++) {
        active_t *p = &act[a];
        if (!serves(c, p->idx))
            continue;
        for (uint32_t b = 0; b < p->nblocks; b++)
            if (!p->got[b] && !p->rq[b]) {
                *idx = p->idx;
                *off = b * BLOCK;
                *len = blen(p, b);
                p->rq[b]++;
                return 1;
            }
    }
    if (nact < act_cap) {
        int64_t best = -1;
        for (uint32_t i = 0; i < t->npieces; i++)
            if (!t->have[i] && !act_flag[i] && serves(c, i) && (best < 0 || avail[i] < avail[best]))
                best = i;
        if (best >= 0) {
            int a = tr_act_new(t, (uint32_t)best);
            if (a >= 0) {
                active_t *p = &act[a];
                *idx = p->idx;
                *off = 0;
                *len = blen(p, 0);
                p->rq[0]++;
                return 1;
            }
        }
    }
    if ((uint32_t)nact == t->npieces - g_nhave)
        for (int a = 0; a < nact; a++) {
            active_t *p = &act[a];
            if (!serves(c, p->idx))
                continue;
            for (uint32_t b = 0; b < p->nblocks; b++)
                if (!p->got[b] && p->rq[b] < 3 && !conn_has_req(c, p->idx, b * BLOCK)) {
                    *idx = p->idx;
                    *off = b * BLOCK;
                    *len = blen(p, b);
                    p->rq[b]++;
                    return 1;
                }
        }
    else if (nact >= act_cap)
        return pick_late(c, now, idx, off, len);
    return 0;
}
void tr_fill_requests(torrent_t *t, conn_t *c, int64_t now) {
    if (c->dead || c->state != PS_ACTIVE || c->peer_choking || !c->am_interested || now < c->pick_retry)
        return;
    int target = 16 + (int)(c->rate * 1.5 / BLOCK);
    // Before the first two-second rate sample, grow by one request per delivered
    // block once the peer has returned a full initial window.
    if (!c->rate_mark && c->got >= 16 * BLOCK)
        target = 16 + (int)(c->got / BLOCK);
    if (target > MAX_REQ)
        target = MAX_REQ;
    if (target > c->reqq)
        target = c->reqq;
    if (c->snubbed)
        target = 1;
    if (!c->request_window)
        PLOG("Peer %s: request window %d blocks (%d KB), remote limit %d", c->addr, target, target * BLOCK / 1024,
             c->reqq);
    c->request_window = target;
    while (c->nrq < target && !c->dead) {
        uint32_t i, o, l;
        if (opts.down_limit && down_tokens <= 0)
            break; /* the speed limit: asking again once the budget has refilled */
        if (!pick(t, c, now, &i, &o, &l)) {
            if (!c->nrq && c->has_unserved) { // nothing else to ask this peer for: give those pieces another chance
                memset(c->unserved, 0, (t->npieces + 7) / 8);
                c->has_unserved = 0;
                continue;
            }
            c->pick_retry = now + 1000;
            break;
        }
        if (opts.down_limit)
            down_tokens -= l;
        preq_t *r = &c->rq[c->nrq++];
        r->piece = i;
        r->off = o;
        r->len = l;
        r->sent = now;
        tr_msg3(c, 6, 3, i, o, l);
    }
}

// The piece did not match its hash: blame its senders (banning repeat offenders) and fetch it again.
static void piece_rejected(torrent_t *t, int a) {
    (void)t;
    active_t *p = &act[a];
    uint32_t idx = p->idx;
    stats.hashfail++;
    LOG("Piece %u failed hash check; downloading it again", idx);
    for (uint32_t b = 0; b < p->nblocks; b++) {
        int ci = p->from[b];
        if (ci < 0)
            continue;
        int dup = 0;
        for (uint32_t k = 0; k < b && !dup; k++)
            dup = p->from[k] == ci;
        if (dup)
            continue;
        int ban = 0;
        pthread_mutex_lock(&st_lock);
        if ((size_t)ci < ncands) {
            cands[ci].hashfail++;
            ban = cands[ci].hashfail >= 6;
        }
        pthread_mutex_unlock(&st_lock);
        if (ban)
            for (int k = 0; k < MAX_CONN; k++)
                if (conns[k].state && conns[k].cand == ci)
                    tr_conn_kill(&conns[k], K_BAN, "sent corrupt data repeatedly");
    }
    memset(p->got, 0, p->nblocks);
    memset(p->saved, 0, p->nblocks);
    memset(p->rq, 0, p->nblocks);
    for (uint32_t b = 0; b < p->nblocks; b++)
        p->from[b] = -1;
    p->ngot = 0;
    for (int k = 0; k < MAX_CONN; k++) {
        conn_t *c = &conns[k];
        for (int i = c->nrq - 1; i >= 0; i--)
            if (c->rq[i].piece == idx)
                c->rq[i] = c->rq[--c->nrq];
        c->pick_retry = 0;
    }
}

// The piece is verified and on disk: announce it to the peers, release its buffer and checkpoint.
static void piece_accepted(torrent_t *t, int a, int64_t now) {
    uint32_t idx = act[a].idx, plen = act[a].len;
    tr_act_free(a);
    t->have[idx] = 1;
    g_nhave++;
    g_have_bytes += plen;
    for (int k = 0; k < MAX_CONN; k++) {
        conn_t *c = &conns[k];
        c->pick_retry = 0;
        if (c->state != PS_ACTIVE || c->dead)
            continue;
        tr_msg3(c, 4, 1, idx, 0, 0);
        if (bit(c->bf, idx) && c->wanted) {
            c->wanted--;
            if (!c->wanted && c->am_interested) {
                c->am_interested = 0;
                tr_msg(c, 3, NULL, 0);
            }
        }
    }
    if (g_nhave == 1 || t->npieces <= 100 || g_nhave % (t->npieces / 100) == 0 || g_nhave == t->npieces)
        LOG("Piece %u ok (%u/%u pieces, %llu/%llu bytes)", idx, g_nhave, t->npieces, (unsigned long long)g_have_bytes,
            (unsigned long long)t->total);
    if (t->resume && !t->resume->first_piece_saved) { // the first one is worth keeping at once
        t->resume->first_piece_saved = 1;
        t->resume->save_at = now;
    }
    tr_report_now("Downloading", tr_active_peers());
    if (tr_stopped()) {
        g_stopped = 1;
        g_halt = 1;
    }
}

// Applies the outcome of tr_piece_store() to the active piece in slot a. Network thread only.
void tr_piece_result(torrent_t *t, int a, int status, int err, int64_t now) {
    switch (status) {
    case PIECE_OK:
        piece_accepted(t, a, now);
        break;
    case PIECE_BAD_HASH:
        piece_rejected(t, a);
        break;
    default:
        LOG("Disk write failed for piece %u: " EFMT, act[a].idx, EARG(err));
        g_halt = 1;
        break;
    }
}

// Called when the last block of a piece has arrived. With a hasher thread the result comes back through
// tr_hasher_collect(); otherwise the piece is checked and written right here.
void tr_piece_done(torrent_t *t, int a, int64_t now) {
    if (tr_hasher_submit(t, a))
        return;
    int err = 0;
    int status = tr_piece_store(t, act[a].idx, act[a].buf, act[a].len, &err);
    tr_piece_result(t, a, status, err, now);
}
