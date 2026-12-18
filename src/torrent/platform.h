// Services the engine needs from the operating system. platform_ps4.c uses the OpenOrbis SDK and
// platform_posix.c serves host builds (tests, other projects); the Makefile selects one of them.
#ifndef TORRENT_PLATFORM_H
#define TORRENT_PLATFORM_H
#include <stdint.h>

#ifdef PORTAL_HOST
#define TR_PLATFORM_DIRECT_DNS 0
#else
// The console's resolver can fail where a direct UDP query to a DNS server succeeds.
#define TR_PLATFORM_DIRECT_DNS 1
#endif

// Creates one resolver handle per discovery thread. Returns 0, or -1 after setting the session error.
int tr_platform_open(int ids[3]);
void tr_platform_close(int ids[3]);
// Wakes resolvers that are blocked so a stopping torrent does not wait for them.
void tr_platform_abort(const int ids[3]);
// Resolves an IPv4 address with the system resolver. Returns 0 on success.
int tr_platform_resolve(int rid, const char *host, uint32_t *ip);
// Writes up to cap network-order DNS server addresses and returns how many.
int tr_platform_dns_servers(uint32_t *out, int cap);
// Writes the network-order address of the default gateway. Returns 0 on success.
int tr_platform_gateway(uint32_t *ip);
#endif
