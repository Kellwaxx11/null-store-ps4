// Per-session state, clock, logging and small helpers.
#include "internal.h"

static pthread_key_t session_key;
static pthread_once_t session_key_once = PTHREAD_ONCE_INIT;
static pthread_mutex_t log_lock = PTHREAD_MUTEX_INITIALIZER;
static unsigned next_log_id;
unsigned tr_session_next_id(void) {
    return __atomic_add_fetch(&next_log_id, 1, __ATOMIC_RELAXED);
}
static void create_session_key(void) {
    pthread_key_create(&session_key, NULL);
}
torrent_session *tr_session_current(void) {
    pthread_once(&session_key_once, create_session_key);
    return (torrent_session *)pthread_getspecific(session_key);
}
void tr_session_bind(torrent_session *s) {
    pthread_once(&session_key_once, create_session_key);
    pthread_setspecific(session_key, s);
}
unsigned tr_session_random(void) {
    unsigned x = __atomic_add_fetch(&tr_session_current()->ctx_random_state, 0x9e3779b9u, __ATOMIC_RELAXED);
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

int tr_stopped(void) {
    return callbacks && callbacks->stopped && callbacks->stopped(callbacks->user);
}
void tr_fail(const char *s) {
    snprintf(last_error, sizeof last_error, "%s", s);
}
/* ---------------- threads, time, logging ---------------- */
int tr_quitting(void) {
    return __atomic_load_n(&g_quit, __ATOMIC_ACQUIRE);
}
void tr_init_locks(void) {
    pthread_mutex_init(&st_lock, NULL);
    pthread_mutex_init(&time_lock, NULL);
}
/* Wall clock adjusted so it never runs backwards. */
int64_t tr_now_ms(void) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    int64_t raw = (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
    pthread_mutex_lock(&time_lock);
    int64_t v = raw + time_offset;
    if (v < time_last) {
        time_offset += time_last - v;
        v = time_last;
    }
    time_last = v;
    pthread_mutex_unlock(&time_lock);
    return v;
}
void tr_sleep_ms(int ms) {
    struct timespec d = {ms / 1000, (long)(ms % 1000) * 1000000L};
    nanosleep(&d, NULL);
}
// The log file is shared by all sessions of the process; it follows the directory the last session asked for.
static FILE *log_file;
static long log_size;
static char log_dir[256];

static void log_file_open(const char *dir) {
    char path[300], previous[300];
    snprintf(path, sizeof path, "%s/torrent.log", dir);
    snprintf(previous, sizeof previous, "%s/torrent.log.previous", dir);
    if (log_file && strcmp(dir, log_dir)) {
        fclose(log_file);
        log_file = NULL;
    }
    if (!log_file) {
        mkdir(dir, 0777);
        snprintf(log_dir, sizeof log_dir, "%s", dir);
        log_file = fopen(path, "a");
        log_size = 0;
        if (log_file && fseek(log_file, 0, SEEK_END) == 0)
            log_size = ftell(log_file);
    }
    if (log_file && log_size > 1024 * 1024) {
        fclose(log_file);
        rename(path, previous);
        log_file = fopen(path, "w");
        log_size = 0;
    }
}

void tr_log(const char *fmt, ...) {
    char body[600], line[700];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(body, sizeof body, fmt, ap);
    va_end(ap);
    int64_t t = tr_now_ms() - log_t0;
    if (t < 0)
        t = 0;
    snprintf(line, sizeof line, "[%5lld.%03lld][job %u] %s", (long long)(t / 1000), (long long)(t % 1000),
             tr_session_current()->ctx_log_id, body);
    const torrent_callbacks *cb = callbacks;
    pthread_mutex_lock(&log_lock);
    if (cb && cb->log)
        cb->log(cb->user, line);
    if (cb && cb->data_dir && cb->data_dir[0] && strlen(cb->data_dir) < sizeof log_dir) {
        log_file_open(cb->data_dir);
        if (log_file) {
            int k = fprintf(log_file, "%s\n", line);
            if (k > 0)
                log_size += k;
            fflush(log_file);
        }
    }
#ifdef PORTAL_HOST
    if (getenv("PORTAL_TORRENT_LOG"))
        fprintf(stderr, "[torrent %5lld.%03lld][job %u] %s\n", (long long)(t / 1000), (long long)(t % 1000),
                tr_session_current()->ctx_log_id, body);
#endif
    pthread_mutex_unlock(&log_lock);
}

void tr_log_close(void) {
    pthread_mutex_lock(&log_lock);
    if (log_file)
        fflush(log_file);
    pthread_mutex_unlock(&log_lock);
}

const char *tr_ename(int e) {
    switch (e) {
    case 0:
        return "no error";
    case EINTR:
        return "interrupted";
    case ENOENT:
        return "not found";
    case EACCES:
        return "permission denied";
    case EMFILE:
        return "too many open files";
    case EPIPE:
        return "broken pipe";
    case EAGAIN:
        return "would block";
    case EINPROGRESS:
        return "in progress";
    case EALREADY:
        return "already in progress";
    case EADDRINUSE:
        return "address in use";
    case EADDRNOTAVAIL:
        return "address not available";
    case ENETDOWN:
        return "network down";
    case ENETUNREACH:
        return "network unreachable";
    case ECONNABORTED:
        return "connection aborted";
    case ECONNRESET:
        return "connection reset";
    case ENOBUFS:
        return "no buffer space";
    case EISCONN:
        return "already connected";
    case ENOTCONN:
        return "not connected";
    case ETIMEDOUT:
        return "timed out";
    case ECONNREFUSED:
        return "connection refused";
    case EPROTONOSUPPORT:
        return "protocol unsupported";
    case EOPNOTSUPP:
        return "operation unsupported";
    case ECANCELED:
        return "cancelled";
#ifdef EHOSTDOWN
    case EHOSTDOWN:
        return "host down";
#endif
    case EHOSTUNREACH:
        return "host unreachable";
    default:
        return "error";
    }
}

int tr_ci_eq(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        int x = (unsigned char)a[i], y = (unsigned char)b[i];
        if (x >= 'A' && x <= 'Z')
            x += 32;
        if (y >= 'A' && y <= 'Z')
            y += 32;
        if (x != y || !x)
            return 0;
    }
    return 1;
}
void tr_addr_str(char out[24], uint32_t ip_be, uint16_t port) {
    const uint8_t *b = (const uint8_t *)&ip_be;
    snprintf(out, 24, "%u.%u.%u.%u:%u", b[0], b[1], b[2], b[3], port);
}
