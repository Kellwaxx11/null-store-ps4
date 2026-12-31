// Platform services for the PS4: the console's resolver pool and its configured DNS servers.
#include "internal.h"
#include <orbis/libkernel.h>
#include <orbis/Net.h>
#include <orbis/NetCtl.h>

int tr_platform_open(int ids[3]) {
    for (int i = 0; i < 3; i++)
        ids[i] = -1;
    int pool = sceNetPoolCreate("NULL_store Torrent", 256 * 1024, 0);
    if (pool < 0) {
        tr_fail("Cannot allocate torrent network pool");
        return -1;
    }
    net_pool = pool;
    for (int i = 0; i < 3; i++) {
        ids[i] = sceNetResolverCreate("NULL_store Torrent", pool, 0);
        if (ids[i] < 0) {
            LOG("sceNetResolverCreate failed: 0x%08x", (unsigned)ids[i]);
            tr_platform_close(ids);
            tr_fail("Cannot start torrent DNS resolver");
            return -1;
        }
    }
    return 0;
}

void tr_platform_close(int ids[3]) {
    for (int i = 0; i < 3; i++) {
        if (ids[i] >= 0)
            sceNetResolverDestroy(ids[i]);
        ids[i] = -1;
    }
    if (net_pool > 0)
        sceNetPoolDestroy(net_pool);
    net_pool = 0;
}

void tr_platform_abort(const int ids[3]) {
    for (int i = 0; i < 3; i++)
        if (ids[i] >= 0)
            sceNetResolverAbort(ids[i], 0);
}

int tr_platform_resolve(int rid, const char *host, uint32_t *ip) {
    OrbisNetInAddr a;
    int r = sceNetResolverStartNtoa(rid, host, &a, 0, 0, 0);
    if (r >= 0) {
        *ip = a.s_addr;
        return 0;
    }
    LOG("DNS %s: system resolver error 0x%08x; retrying", host, (unsigned)r);
    if (tr_quitting())
        return -1;
    r = sceNetResolverStartNtoa(rid, host, &a, 5, 2, 0);
    if (r >= 0) {
        *ip = a.s_addr;
        return 0;
    }
    LOG("DNS %s: system resolver retry error 0x%08x; trying direct DNS", host, (unsigned)r);
    return -1;
}

int tr_platform_dns_servers(uint32_t *out, int cap) {
    int n = 0;
    OrbisNetCtlInfo info;
    sceNetCtlInit();
    for (int code = 17; code <= 18 && n < cap; code++) {
        memset(&info, 0, sizeof info);
        if (sceNetCtlGetInfo(code, &info) < 0)
            continue;
        char s[17];
        memcpy(s, code == 18 ? info.secondary_dns : info.primary_dns, 16);
        s[16] = 0;
        struct in_addr ia;
        if (inet_pton(AF_INET, s, &ia) == 1 && ia.s_addr)
            out[n++] = ia.s_addr;
    }
    return n;
}

int tr_platform_gateway(uint32_t *ip) {
    OrbisNetCtlInfo info;
    memset(&info, 0, sizeof info);
    sceNetCtlInit();
    if (sceNetCtlGetInfo(ORBIS_NET_CTL_INFO_DEFAULT_ROUTE, &info) < 0)
        return -1;
    char s[17];
    memcpy(s, info.default_route, 16);
    s[16] = 0;
    struct in_addr ia;
    if (inet_pton(AF_INET, s, &ia) != 1 || !ia.s_addr)
        return -1;
    *ip = ia.s_addr;
    return 0;
}
