// Platform services for host builds: POSIX name resolution and no network pool.
#include "internal.h"
#include <netdb.h>

int tr_platform_open(int ids[3]) {
    for (int i = 0; i < 3; i++)
        ids[i] = -1;
    return 0;
}

void tr_platform_close(int ids[3]) {
    for (int i = 0; i < 3; i++)
        ids[i] = -1;
}

void tr_platform_abort(const int ids[3]) {
    (void)ids;
}

int tr_platform_resolve(int rid, const char *host, uint32_t *ip) {
    (void)rid;
    struct addrinfo hints, *ai = NULL;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, NULL, &hints, &ai)) {
        LOG("DNS %s: lookup failed", host);
        return -1;
    }
    *ip = ((struct sockaddr_in *)ai->ai_addr)->sin_addr.s_addr;
    freeaddrinfo(ai);
    return 0;
}

int tr_platform_dns_servers(uint32_t *out, int cap) {
    (void)out;
    (void)cap;
    return 0;
}

// Host builds only map ports when a test supplies a fake router (see portmap.c), so there is no gateway to find.
int tr_platform_gateway(uint32_t *ip) {
    (void)ip;
    return -1;
}
