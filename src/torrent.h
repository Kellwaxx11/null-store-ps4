#ifndef PORTAL_TORRENT_H
#define PORTAL_TORRENT_H
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
/* User settings for the engine (Settings > Download Settings). A NULL pointer in torrent_callbacks keeps the defaults. */
typedef struct {
    int upload;            /* 1: serve pieces to peers, 0: download only */
    uint32_t down_limit;   /* bytes per second, 0 is unlimited */
    uint32_t up_limit;     /* bytes per second, 0 is unlimited */
    int max_conn;          /* peer connections, capped by the engine's own maximum */
    int dht;               /* 1: look peers up in the DHT */
    int port_forward;      /* 1: ask the router for the listening port (NAT-PMP/UPnP) */
    int encryption;        /* 0: plain first, encrypted when a peer needs it; 1: encrypted first; 2: encrypted only; 3: never */
    int seed_mode;         /* after the download: 0 stop, 1 until the upload ratio is reached, 2 for a time */
    uint32_t seed_value;   /* seed_mode 1: ratio in hundredths; seed_mode 2: minutes */
    uint32_t no_peers_minutes; /* give up when no peer is known after this long, 0 is 10 */
    uint32_t stall_minutes;    /* give up when peers are known but send no data for this long, 0 is 30 */
    uint32_t direct_streams;   /* parallel HTTP(S) byte-range connections */
    uint32_t package_source;   /* 0: NULL_store downloader, 1: PS4 system downloader */
} torrent_options;
/* Concurrent calls keep independent torrent/network state. HTTP results must be malloc-owned. */
typedef struct {
    void *user;
    unsigned char *(*http)(void *, const char *, size_t *);
    int (*stopped)(void *);
    void (*progress)(void *, const char *, uint64_t, uint64_t, unsigned);
    void (*error)(void *, const char *);
    /* Optional cumulative payload bytes for live throughput before piece verification. */
    void (*traffic)(void *, uint64_t);
    /* Optional: receives every log line, already timestamped. */
    void (*log)(void *, const char *);
    /* Optional: directory for a rotating torrent.log (created if missing). NULL keeps the log off disk. */
    const char *data_dir;
    /* Optional: NULL keeps the defaults (upload on, no limits, everything on, no seeding afterwards). */
    const torrent_options *options;
    /* Optional: called once, from the engine's thread, when every piece is verified and the files are flushed.
       With seeding on, torrent_run keeps serving peers after this call until the seeding limit or stopped(). */
    void (*completed)(void *);
} torrent_callbacks;
/* 0 completed, 1 stopped with files retained, 2 gave up waiting for peers or data (files retained, retry later), -1 failed. Rechecks existing pieces. */
/* Query a public HTTP tracker without announcing or joining the swarm. */
typedef unsigned char *(*torrent_preview_fetch)(void*,const char*,size_t*);
int torrent_swarm_preview(const unsigned char*,size_t,torrent_preview_fetch,void*,int*,int*);
uint64_t torrent_metadata_size(const unsigned char*,size_t);
/* Also accepts a magnet URI, which is identified by the hash it names. */
int torrent_identity(const unsigned char*,size_t,char out[41]);
/* 1 when the bytes are a magnet URI. torrent_run() fetches its metadata from peers. */
int torrent_is_magnet(const unsigned char*,size_t);
int torrent_run(const char *metainfo, const char *destination, const torrent_callbacks *callbacks);
#ifdef __cplusplus
}
#endif
#endif
