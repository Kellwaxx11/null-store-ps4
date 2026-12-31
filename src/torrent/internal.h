#ifndef TORRENT_INTERNAL_H
#define TORRENT_INTERNAL_H
/* Private interface shared by the modules of the BitTorrent engine. Applications use torrent.h. */
#if defined(PORTAL_HOST) && defined(__APPLE__)
#define _DARWIN_C_SOURCE

#endif
// BitTorrent transfer engine.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <dirent.h>
#include <time.h>
#include <stdarg.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/select.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <limits.h>
#include <sys/statvfs.h>
#include "../torrent.h"
#include "../path_info.h"
#include "../net_compat.h"
#include <pthread.h>
#include <poll.h>
#include "platform.h"

typedef struct {
    const char *ctx_output_dir;
    const torrent_callbacks *ctx_callbacks;
    torrent_options ctx_opts; /* the callbacks' options, or the defaults */
    double ctx_down_tokens, ctx_up_tokens; /* bytes that may still be requested / served: the speed limits */
    int64_t ctx_rate_clock;
    char ctx_last_error[256];
    int ctx_io_failed, ctx_g_quit;
    unsigned ctx_log_id;
    int ctx_socket_compat;
    int ctx_socket_tuning_logged;
    int64_t ctx_connect_retry_at, ctx_connect_limit_log;
    pthread_mutex_t ctx_st_lock, ctx_time_lock;
    int64_t ctx_time_last, ctx_time_offset, ctx_log_t0;
    void *ctx_dns_cache, *ctx_cands, *ctx_trk, *ctx_g_t, *ctx_conns, *ctx_act, *ctx_act_flag, *ctx_avail;
    size_t ctx_dns_next, ctx_ncands, ctx_ntrk;
    unsigned ctx_src_count[4];
    int ctx_need_peers;
    uint16_t ctx_listen_port;
    uint64_t ctx_st_left, ctx_st_down, ctx_st_up;
    uint32_t ctx_tracker_key;
    char ctx_dht_status[120];
    int ctx_rids[3], ctx_conn_cap, ctx_nact, ctx_act_cap;
    uint32_t ctx_g_nhave, ctx_g_maxmsg;
    uint64_t ctx_g_have_bytes, ctx_g_up_bytes;
    int ctx_g_halt, ctx_g_stopped, ctx_g_private;
    int64_t ctx_g_last_block;
    uint8_t ctx_peer_id[20];
    int ctx_peer_log_budget;
    unsigned ctx_random_state;
    int ctx_net_pool;
    void *ctx_piece_hasher;
    int ctx_portmap_stop;
    struct {
        unsigned attempts, ok, refused, timeout, unreach, other, hs_fail;
        unsigned handshakes, choked_out, idle_out, incoming, hashfail, self, banned;
        uint64_t blocks, payload_bytes, late_requests;
    } stats;
} torrent_session;

#define output_dir (tr_session_current()->ctx_output_dir)
#define callbacks (tr_session_current()->ctx_callbacks)
#define opts (tr_session_current()->ctx_opts)
#define down_tokens (tr_session_current()->ctx_down_tokens)
#define up_tokens (tr_session_current()->ctx_up_tokens)
#define last_error (tr_session_current()->ctx_last_error)
#define io_failed (tr_session_current()->ctx_io_failed)
#define g_quit (tr_session_current()->ctx_g_quit)
#define st_lock (tr_session_current()->ctx_st_lock)
#define time_lock (tr_session_current()->ctx_time_lock)
#define time_last (tr_session_current()->ctx_time_last)
#define time_offset (tr_session_current()->ctx_time_offset)
#define log_t0 (tr_session_current()->ctx_log_t0)
#define dns_cache (*(dns_entry **)&tr_session_current()->ctx_dns_cache)
#define dns_next (tr_session_current()->ctx_dns_next)
#define cands (*(cand_t **)&tr_session_current()->ctx_cands)
#define ncands (tr_session_current()->ctx_ncands)
#define src_count (tr_session_current()->ctx_src_count)
#define need_peers (tr_session_current()->ctx_need_peers)
#define listen_port (tr_session_current()->ctx_listen_port)
#define st_left (tr_session_current()->ctx_st_left)
#define st_down (tr_session_current()->ctx_st_down)
#define st_up (tr_session_current()->ctx_st_up)
#define tracker_key (tr_session_current()->ctx_tracker_key)
#define dht_status (tr_session_current()->ctx_dht_status)
#define trk (*(tracker_t **)&tr_session_current()->ctx_trk)
#define ntrk (tr_session_current()->ctx_ntrk)
#define g_t (*(torrent_t **)&tr_session_current()->ctx_g_t)
#define rids (tr_session_current()->ctx_rids)
#define conns (*(conn_t **)&tr_session_current()->ctx_conns)
#define conn_cap (tr_session_current()->ctx_conn_cap)
#define act (*(active_t **)&tr_session_current()->ctx_act)
#define nact (tr_session_current()->ctx_nact)
#define act_cap (tr_session_current()->ctx_act_cap)
#define act_flag (*(uint8_t **)&tr_session_current()->ctx_act_flag)
#define avail (*(uint16_t **)&tr_session_current()->ctx_avail)
#define g_nhave (tr_session_current()->ctx_g_nhave)
#define g_maxmsg (tr_session_current()->ctx_g_maxmsg)
#define g_have_bytes (tr_session_current()->ctx_g_have_bytes)
#define g_up_bytes (tr_session_current()->ctx_g_up_bytes)
#define g_halt (tr_session_current()->ctx_g_halt)
#define g_stopped (tr_session_current()->ctx_g_stopped)
#define g_private (tr_session_current()->ctx_g_private)
#define g_last_block (tr_session_current()->ctx_g_last_block)
#define stats (tr_session_current()->stats)
#define peer_id (tr_session_current()->ctx_peer_id)
#define peer_log_budget (tr_session_current()->ctx_peer_log_budget)
#define net_pool (tr_session_current()->ctx_net_pool)
#define piece_hasher (tr_session_current()->ctx_piece_hasher)
#define portmap_stop (tr_session_current()->ctx_portmap_stop)
#define socket_compat (tr_session_current()->ctx_socket_compat)

#define BLOCK 16384
#define PIPE 8
#define MAX_META (8u * 1024 * 1024)
/* Shared by every torrent running in this process. Each one gets an equal part, so a high "Active downloads" setting
   does not multiply the sockets and piece buffers until the console runs out of kernel or process memory. */
#define PROCESS_CONN 120
#define PROCESS_PIECE_BYTES (48u * 1024 * 1024)

#ifdef PORTAL_HOST
#define LOG_HINT ""
#else
#define LOG_HINT " See torrent.log."

#endif

#define EFMT "%s (errno %d)"
#define EARG(e) tr_ename(e), (e)

typedef struct B {
    char t; // i, s, l, d
    long long i;
    const uint8_t *s;
    size_t n;
    struct B **v;
    size_t cnt;             // list items / dict key,value pairs
    const uint8_t *st, *en; // raw span
} B;

typedef struct {
    char host[128];
    uint32_t ip;
    int ok;
    int64_t until;
} dns_entry;

typedef struct {
    char path[1024];
    uint64_t len, off, on_disk; /* on_disk: size when it was opened */
    int fd, dirty;
} tfile_t;
typedef struct resume_state resume_state;
typedef struct {
    uint8_t ihash[20];
    char name[256];
    uint64_t total;
    uint32_t plen, npieces;
    const uint8_t *hashes;
    tfile_t *files;
    size_t nfiles;
    uint8_t *have;
    uint8_t *unproven; /* seed_only: pieces not hashed yet in this run */
    uint32_t nhave;
    char **trackers;
    size_t ntrackers;
    B *root;
    resume_state *resume;
} torrent_t;

typedef struct {
    uint32_t ip;
    uint16_t port;
} peer_t;

static inline uint32_t be32(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static inline void put32(uint8_t *p, uint32_t v) {
    p[0] = v >> 24;
    p[1] = v >> 16;
    p[2] = v >> 8;
    p[3] = v;
}

#define MAX_CAND 2000
#define STARVED_REANNOUNCE_S 45
#define MIN_USEFUL_PEERS 5
#define MIN_ELIGIBLE_PEERS 10
enum { SRC_TRACKER = 0, SRC_DHT = 1, SRC_PEX = 2, SRC_CACHE = 3, SRC_COUNT = 4 };
enum { C_IDLE = 0, C_ACTIVE = 1, C_BANNED = 2 };
typedef struct {
    uint32_t ip, seen;
    uint16_t port;
    uint8_t src, state, fails, hashfail, worked;
    uint8_t mse; // 0 untried, 1 try encryption next, 2 encryption failed, 3 encryption works
    int64_t retry_at;
} cand_t;

typedef struct {
    const char *url;
    char host[64];
    int udp, started, fails, interval, min_interval, seeders, leechers;
    int64_t next, last_try, last_success, cid_time;
    unsigned last_peers, total_peers;
    uint8_t cid[8];
    char trackerid[200];
    char status[112];
} tracker_t;

static inline int bit(const uint8_t *bf, uint32_t i) {
    return bf[i >> 3] & (0x80 >> (i & 7));
}
#define MAX_CONN 60
#define MAX_HALF 24
#define MAX_REQ 128
#define MAX_UPQ 32
enum { PS_FREE = 0, PS_CONNECTING, PS_HANDSHAKE, PS_ACTIVE };
enum { K_FAIL = 0, K_IDLE, K_CHOKED, K_BAN, K_QUIT };
/* A connect() running on a worker thread; shared by net.c and the peer table. */
typedef struct {
    pthread_mutex_t lock;
    int fd, owner, done, cancelled, error;
    uint32_t ip;
    uint16_t port;
    int64_t elapsed;
} connect_job;
typedef struct {
    uint8_t s[256];
    uint8_t i, j;
} rc4_t;

typedef struct {
    uint32_t piece, off, len;
    int64_t sent;
} preq_t;
typedef struct {
    int fd, state, incoming, cand, ext, ut_pex, reqq, snubbed, dead, kind;
    char why[96];
    connect_job *connector;
    // Message stream encryption: negotiation state, and the ciphers once RC4 was chosen.
    struct mse *mse;
    int use_mse, encrypted_session, mse_hint, rx_on, tx_on;
    int64_t rx_left; // bytes still to decrypt when only the initial payload is encrypted; -1 means all
    rc4_t rx, tx;
    uint32_t ip;
    uint16_t port;
    char addr[24];
    uint8_t pid[20];
    uint8_t *rbuf;
    size_t rlen, rcap;
    uint8_t *wbuf;
    size_t wlen, wcap;
    uint64_t pending_upload; // Payload awaiting a complete socket flush.
    uint8_t *bf;
    uint8_t *unserved; // pieces whose requests ran out of time here; asked for again when nothing else is left
    int has_unserved;
    uint32_t wanted, npeer;
    int peer_choking, am_interested, peer_interested, am_choking, optimistic, request_window;
    int64_t t_open, last_recv, last_send, since_choked, last_interest, last_block, pick_retry;
    uint64_t got, sent, rate_mark;
    double rate;
    preq_t rq[MAX_REQ];
    int nrq;
    preq_t up[MAX_UPQ];
    int nup;
} conn_t;
typedef struct {
    uint32_t idx, len, nblocks, ngot;
    uint8_t *buf, *got, *rq, *saved;
    uint8_t (*sum)[20]; // hash of each saved block, so a checkpoint does not read it again
    int *from;
    uint8_t verifying; // handed to the hasher thread; its buffer is read-only until the result is collected
} active_t;
#define PLOG(...)                                                                                                      \
    do {                                                                                                               \
        if (peer_log_budget > 0) {                                                                                     \
            peer_log_budget--;                                                                                         \
            LOG(__VA_ARGS__);                                                                                          \
        }                                                                                                              \
    } while (0)

static inline uint32_t blen(const active_t *p, uint32_t b) {
    return b + 1 == p->nblocks ? p->len - b * BLOCK : BLOCK;
}

/* Resume indexes are hints, never proof of a verified piece. All saved complete
   pieces are SHA-1 checked on reopen; partial blocks have their own checksums and
   still pass the torrent's whole-piece hash before becoming available to peers.
   Sidecars live next to the metainfo, outside the torrent's file namespace. */
#define RESUME_BLOCKS 4096u
#define RESUME_PEERS 128u
#define RESUME_HEADER 72u
typedef struct {
    uint32_t piece, block;
    uint8_t hash[20];
} resume_block;
typedef struct {
    uint32_t ip, seen, retry;
    uint16_t port;
    uint8_t fails, worked, banned;
} resume_peer;
struct resume_state {
    char path[1100];
    uint8_t *indexed;
    resume_block *blocks;
    uint32_t nblocks, npeers;
    resume_peer peers[RESUME_PEERS];
    int valid, first_piece_saved, warned;
    int64_t save_at, saved_at;
    uint64_t saved_blocks; // stats.blocks and g_nhave at the last good save: nothing new arrived while they are the same
    uint32_t saved_have;
};
typedef struct checkpoint checkpoint_t;

#define LOG tr_log

/* ---- state and functions shared between modules ---- */
extern int tr_connect_workers;
unsigned tr_session_next_id(void);
void tr_log(const char *fmt, ...);
int tr_act_find(uint32_t idx);
void tr_act_free(int a);
int tr_act_new(torrent_t *t, uint32_t idx);
unsigned tr_active_peers(void);
int tr_add_candidate(uint32_t ip, uint16_t port, int src);
unsigned tr_add_compact(const uint8_t *s, size_t n, int src);
void tr_addr_str(char out[24], uint32_t ip_be, uint16_t port);
void tr_bfree(B *b);
B *tr_bget(B *d, const char *key);
B *tr_bparse(const uint8_t **p, const uint8_t *end, int depth);
int tr_checkpoint_restore(torrent_t *t);
// checkpoint.c: take() and apply() belong to the network thread, store() does all the disk work on any thread.
void tr_checkpoint_save(torrent_t *t);
void tr_checkpoint_request(torrent_t *t, int64_t now);
checkpoint_t *tr_checkpoint_take(torrent_t *t);
void tr_checkpoint_store(torrent_t *t, checkpoint_t *cp);
void tr_checkpoint_apply(torrent_t *t, checkpoint_t *cp, int stored);
int tr_ci_eq(const char *a, const char *b, size_t n);
int tr_component(char *out, size_t cap, B *b);
void tr_conn_close(torrent_t *t, conn_t *c, int64_t now);
void tr_conn_connect_finish(conn_t *c, int64_t now);
void tr_conn_flush(conn_t *c, int64_t now);
void tr_conn_init(conn_t *c, int fd, uint32_t ip, uint16_t port, int cand, int state, int64_t now);
void tr_conn_kill(conn_t *c, int kind, const char *fmt, ...);
void tr_conn_read(torrent_t *t, conn_t *c, int64_t now);
int tr_conn_slot(void);
int tr_finish_files(torrent_t *t);
int tr_conn_start(int ci, int64_t now);
int64_t tr_connect_clock(void);
void tr_connect_job_cancel(connect_job *j);
connect_job *tr_connect_job_start(int fd, uint32_t ip, uint16_t port);
int tr_connect_job_take(connect_job *j, int *fd, int *error, int64_t *elapsed);
uint32_t tr_count_have(torrent_t *t);
void *tr_dht_thread(void *arg);
const char *tr_ename(int e);
void tr_fail(const char *s);
void tr_fill_requests(torrent_t *t, conn_t *c, int64_t now);
void tr_free_torrent(torrent_t *t);
uint64_t tr_have_bytes(torrent_t *t);
int tr_http_raw(const char *url, int rid, uint8_t **body, size_t *blen, char *why, size_t whycap, int depth);
void tr_init_locks(void);
int tr_init_socket_transport(void);
int tr_io_range(torrent_t *t, uint64_t off, uint8_t *buf, size_t n, int wr);
int tr_load_torrent(torrent_t *t, const uint8_t *data, size_t len);
void tr_log_close(void);
int tr_mkpath(const char *path);
void tr_msg(conn_t *c, uint8_t id, const void *payload, uint32_t n);
void tr_msg3(conn_t *c, uint8_t id, int cnt, uint32_t a, uint32_t b, uint32_t d);
int tr_nb_accept(int fd, struct sockaddr *address, socklen_t *length);
int tr_nb_socket(int domain, int type);
void tr_no_sigpipe(int fd);
void tr_note_connect_error(conn_t *c, int e);
int64_t tr_now_ms(void);
void tr_piece_done(torrent_t *t, int a, int64_t now);
uint32_t tr_piece_len(torrent_t *t, uint32_t i);
int tr_quitting(void);
int tr_recheck(torrent_t *t);
int tr_assume_complete(torrent_t *t);
int tr_prove_piece(torrent_t *t, uint32_t i);
void tr_report(torrent_t *t, const char *phase, unsigned peers);
void tr_report_now(const char *phase, unsigned peers);
void tr_req_drop(conn_t *c, int i, int cancel);
void tr_req_expire(conn_t *c, int i);
int tr_resolve(const char *host, uint32_t *ip, int rid);
void tr_resume_free(resume_state *r);
void tr_resume_init(torrent_t *t, const char *metainfo);
int tr_resume_publish(torrent_t *t, const uint8_t *have, const resume_block *blocks, uint32_t nb,
                      const resume_peer *peers, uint32_t np);
void tr_send_handshake(conn_t *c);
int tr_send_wait(int fd, const void *b, size_t n, int timeout_ms);
void tr_session_bind(torrent_session *s);
torrent_session *tr_session_current(void);
unsigned tr_session_random(void);
int tr_setup_trackers(torrent_t *t, int priv);
typedef struct {
    uint32_t h[5];
    uint64_t len;
    uint8_t buf[64];
    size_t n;
} sha1_t;

void sha1_init(sha1_t *c);
void sha1_update(sha1_t *c, const uint8_t *d, size_t l);
void sha1_final(sha1_t *c, uint8_t out[20]);
void tr_sha1(const uint8_t *d, size_t l, uint8_t out[20]);
void tr_sleep_ms(int ms);
ssize_t tr_sock_send(int fd, const void *b, size_t n);
int tr_split_url(const char *url, const char *scheme, char *host, size_t hcap, uint16_t *port, uint16_t defport,
                 const char **path);
int tr_stopped(void);
int tr_swarm(torrent_t *t);
int tr_tcp_open(uint32_t ip, uint16_t port, int timeout_ms, int *err);
void *tr_tracker_http_thread(void *a);
void tr_tracker_summary(char *out, size_t cap);
void *tr_tracker_udp_thread(void *a);
int tr_valid_peer(uint32_t ip, uint16_t port);
int tr_wait_fd(int fd, short events, int timeout_ms);
void tr_wq(conn_t *c, const void *d, size_t n);

// Outcome of checking a finished piece against its hash and writing it to the files.
enum { PIECE_OK = 0, PIECE_BAD_HASH, PIECE_WRITE_FAILED };
int tr_piece_store(torrent_t *t, uint32_t idx, const uint8_t *buf, uint32_t len, int *err);
void tr_piece_result(torrent_t *t, int a, int status, int err, int64_t now);

// hasher.c: verification and disk writes on a worker thread.
int tr_hasher_start(torrent_t *t);
int tr_hasher_submit(torrent_t *t, int a);
int tr_hasher_pending(void);
int tr_hasher_save(checkpoint_t *cp);
int tr_hasher_saving(void);
void tr_hasher_collect(torrent_t *t, int64_t now);
void tr_hasher_stop(torrent_t *t, int64_t now);

// portmap.c: NAT-PMP / UPnP port forwarding for the listening socket.
int tr_portmap_enabled(void);
void *tr_portmap_thread(void *arg);
void tr_portmap_request_stop(void);

// mse.c: message stream encryption.
void tr_rc4_init(rc4_t *r, const uint8_t *key, size_t n);
void tr_rc4_crypt(rc4_t *r, uint8_t *buf, size_t n);
void tr_dh_public(const uint8_t priv[20], uint8_t pub[96]);
void tr_dh_secret(const uint8_t priv[20], const uint8_t peer[96], uint8_t secret[96]);
int tr_mse_begin(conn_t *c);
int tr_mse_accept(conn_t *c);
int tr_mse_step(conn_t *c);
void tr_mse_free(conn_t *c);
void tr_mse_decrypt(conn_t *c, uint8_t *buf, size_t n);

// peer.c additions used by mse.c and swarm.c
void tr_wq_raw(conn_t *c, const void *d, size_t n);
void tr_build_handshake(uint8_t hs[68]);
void tr_conn_begin_handshake(conn_t *c);

#endif
