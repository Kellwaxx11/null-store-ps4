#ifndef PORTAL_TORRENT_H
#define PORTAL_TORRENT_H
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
/* User settings for the engine (Settings > Torrent client). A NULL pointer in torrent_callbacks keeps the defaults. */
typedef struct {
    int upload;            /* 1: serve pieces to peers, 0: download only */
    uint32_t down_limit;   /* bytes per second, 0 is unlimited */
    uint32_t up_limit;     /* bytes per second, 0 is unlimited */
    int max_conn;          /* peer connections, capped by the engine's own maximum */
    int dht;               /* 1: look peers up in the DHT */
    int port_forward;      /* 1: ask the router for the listening port (NAT-PMP/UPnP) */
    int encryption;        /* 0: plain first, encrypted when a peer needs it; 1: encrypted first; 2: encrypted only; 3: never */
    int seed_mode;         /* after the download: 0 stop, 1 until the upload ratio is reached, 2 for a time, 3 until stopped */
    uint32_t seed_value;   /* seed_mode 1: ratio in hundredths; seed_mode 2: minutes */
    uint32_t no_peers_minutes; /* give up when no peer is known after this long, 0 is 10 */
    uint32_t stall_minutes;    /* give up when peers are known but send no data for this long, 0 is 30 */
    int full_check;            /* 1: hash every piece on disk, even those missing from the resume index */
    int seed_only;             /* 1: share finished files. They are opened read-only and never downloaded again.
                                  Each piece is hashed when a peer first asks for it instead of all of them up front. */
    uint64_t seed_uploaded;    /* bytes uploaded and time spent in earlier seeding runs, counted against the limit */
    uint64_t seed_elapsed_ms;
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
    /* Optional: called once after the saved files were checked, before any peer is contacted.
       have is less than total when a piece is missing or damaged and will be downloaded. */
    void (*checked)(void *, uint64_t have, uint64_t total);
    /* Optional: called while seeding with the totals to store for the next run. */
    void (*seeding)(void *, uint64_t uploaded, uint64_t elapsed_ms);
    /* Optional. While idle, return nonzero to release this slot for another job.
       Without a request to yield, keep discovering peers indefinitely. */
    int (*yield_if_idle)(void *);
} torrent_callbacks;
/* Query a public HTTP tracker without announcing or joining the swarm. */
typedef unsigned char *(*torrent_preview_fetch)(void*,const char*,size_t*);
int torrent_swarm_preview(const unsigned char*,size_t,torrent_preview_fetch,void*,int*,int*);
uint64_t torrent_metadata_size(const unsigned char*,size_t);
int torrent_identity(const unsigned char*,size_t,char out[41]);
/* Paths are relative, including the torrent's root name. */
typedef int (*torrent_file_visitor)(void*, const char*, uint64_t);
int torrent_list_files(const unsigned char*, size_t, torrent_file_visitor, void*);
typedef int (*torrent_file_open)(void*, const char*);
typedef void (*torrent_bad_range)(void*, const char*, uint64_t, uint64_t);
/* 0 verified, 1 stopped, 2 hash mismatch, -1 invalid metadata or file I/O. */
int torrent_verify_files(const unsigned char*, size_t, torrent_file_open, torrent_bad_range, void*,
                         const torrent_callbacks*);
/* torrent_run: 0 completed, 1 stopped, TORRENT_YIELDED can be retried, -1 failed.
   Stopping and yielding retain the files. A later run reads a sample of the saved pieces, and all of them if one is
   damaged or full_check is set. */
enum { TORRENT_YIELDED = 2 };
#define TORRENT_SEED_DAMAGED "A downloaded file is missing or damaged. Verify the files to repair it."
int torrent_run(const char *metainfo, const char *destination, const torrent_callbacks *callbacks);
#ifdef __cplusplus
}
#endif
#endif
