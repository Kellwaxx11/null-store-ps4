// Shared peer-candidate list.
#include "internal.h"

/* ---------------- shared discovery state (st_lock) ---------------- */

int tr_valid_peer(uint32_t ip, uint16_t port) {
    const uint8_t *b = (const uint8_t *)&ip;
    if (!port || !ip || b[0] == 0 || b[0] >= 224)
        return 0;
#ifndef PORTAL_HOST
    if (b[0] == 127)
        return 0;
#endif
    return 1;
}
int tr_add_candidate(uint32_t ip, uint16_t port, int src) {
    if (!tr_valid_peer(ip, port))
        return 0;
    int added = 0;
    pthread_mutex_lock(&st_lock);
    size_t i = 0;
    for (; i < ncands; i++)
        if (cands[i].ip == ip && cands[i].port == port)
            break;
    if (i == ncands && cands && ncands < MAX_CAND) {
        memset(&cands[ncands], 0, sizeof cands[0]);
        cands[ncands].ip = ip;
        cands[ncands].port = port;
        cands[ncands].src = (uint8_t)src;
        ncands++;
        src_count[src]++;
        added = 1;
    }
    if (i < ncands)
        cands[i].seen = (uint32_t)time(NULL);
    pthread_mutex_unlock(&st_lock);
    return added;
}
