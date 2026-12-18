// Sockets, nonblocking probe, connect workers.
#include "internal.h"

/* ---------------- sockets ---------------- */
/* Descriptor mode changes can be denied in a PS4 package process. In that
   case keep plain sockets, prove MSG_DONTWAIT works, and run connect() on
   bounded detached workers. Workers never reference torrent/session state. */
#ifndef PORTAL_HOST
#ifndef FIONBIO
#define FIONBIO _IOW('f', 126, int)
#endif
#endif
static int set_nonblocking(int fd, int verbose) {
#ifndef PORTAL_HOST
    int enabled = 1, native_result = setsockopt(fd, SOL_SOCKET, PORTAL_SO_NBIO, &enabled, sizeof enabled),
        native_error = native_result < 0 ? errno : 0;
    if (verbose)
        LOG("Socket probe: SO_NBIO=0x%x result=%d errno=%d", PORTAL_SO_NBIO, native_result, native_error);
    if (native_result == 0)
        return 0;
#endif
#ifdef PORTAL_HOST
    if (getenv("PORTAL_TORRENT_FORCE_COMPAT")) {
        if (verbose)
            LOG("Socket probe: simulated F_GETFL/F_SETFL permission denial");
        errno = EACCES;
        return -1;
    }
#endif
    int flags = fcntl(fd, F_GETFL, 0), get_error = flags < 0 ? errno : 0, set_result = -1, set_error = get_error;
    if (flags >= 0) {
        set_result = fcntl(fd, F_SETFL, flags | O_NONBLOCK);
        set_error = set_result < 0 ? errno : 0;
    }
    if (verbose) {
        if (flags < 0)
            LOG("Socket probe: F_GETFL=%d errno=%d; F_SETFL skipped", flags, get_error);
        else
            LOG("Socket probe: F_GETFL=0x%x; F_SETFL=%d errno=%d", flags, set_result, set_error);
    }
    if (set_result == 0)
        return 0;
#ifndef PORTAL_HOST
    int yes = 1, r = ioctl(fd, FIONBIO, &yes), e = r < 0 ? errno : 0;
    if (verbose)
        LOG("Socket probe: FIONBIO=0x%08lx result=%d errno=%d", (unsigned long)FIONBIO, r, e);
    if (r == 0)
        return 0;
    errno = e;
#else
    errno = set_error;
#endif
    return -1;
}
static int socket_timeouts(int fd) {
    struct timeval tv = {0, 250000};
    if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv) < 0)
        return -1;
    return setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
}
int tr_init_socket_transport(void) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) {
        LOG("Socket probe: socket() failed: " EFMT, EARG(errno));
        return -1;
    }
    if (socket_timeouts(fd) < 0) {
        int e = errno;
        close(fd);
        LOG("Socket probe: cannot set safety timeouts: " EFMT, EARG(e));
        errno = e;
        return -1;
    }
    int mode_result = set_nonblocking(fd, 1), mode_error = mode_result < 0 ? errno : 0;
    struct sockaddr_in sa;
    portalAddress4(&sa, htonl(INADDR_LOOPBACK), 0);
    if (bind(fd, (struct sockaddr *)&sa, sizeof sa) < 0) {
        int e = errno;
        close(fd);
        LOG("Socket probe: UDP bind failed: " EFMT, EARG(e));
        errno = e;
        return -1;
    }
    if (mode_result == 0) {
        char byte;
        int64_t began = tr_now_ms();
        ssize_t n = recv(fd, &byte, 1, 0);
        int e = n < 0 ? errno : 0;
        int64_t elapsed = tr_now_ms() - began;
        LOG("Socket probe: descriptor empty recv=%d errno=%d elapsed=%lldms (no MSG_DONTWAIT)", (int)n, e,
            (long long)elapsed);
        if (n < 0 && (e == EAGAIN || e == EWOULDBLOCK) && elapsed < 100) {
            close(fd);
            LOG("Socket transport: descriptor nonblocking verified; no connector workers needed");
            return 0;
        }
        mode_error = EOPNOTSUPP;
        LOG("Socket probe: mode setter returned success but descriptor nonblocking was not confirmed");
    }
    char byte;
    int64_t began = tr_now_ms();
    ssize_t n = recv(fd, &byte, 1, MSG_DONTWAIT);
    int e = n < 0 ? errno : 0;
    int64_t elapsed = tr_now_ms() - began;
    close(fd);
    LOG("Socket probe: MSG_DONTWAIT=0x%x empty UDP recv=%d errno=%d elapsed=%lldms", MSG_DONTWAIT, (int)n, e,
        (long long)elapsed);
    if (n < 0 && (e == EAGAIN || e == EWOULDBLOCK) && elapsed < 100) {
        socket_compat = 1;
        LOG("Socket transport: compatibility mode enabled after mode-change errno=%d; per-call nonblocking I/O, "
            "connector workers, outgoing peers only",
            mode_error);
        return 0;
    }
    LOG("Socket probe FAILED: per-call nonblocking read was not confirmed; stopping before peer I/O");
    errno = EOPNOTSUPP;
    return -1;
}
int tr_nb_socket(int domain, int type) {
    int fd = socket(domain, type, 0);
    if (fd < 0) {
        LOG("Socket creation type=%d failed: " EFMT, type, EARG(errno));
        return fd;
    }
    if ((socket_compat ? socket_timeouts(fd) : set_nonblocking(fd, 0)) < 0) {
        int e = errno;
        LOG("Socket setup fd=%d type=%d method=%s failed: " EFMT, fd, type,
            socket_compat ? "safety timeouts" : "nonblocking", EARG(e));
        close(fd);
        errno = e;
        return -1;
    }
    return fd;
}
int tr_nb_accept(int fd, struct sockaddr *address, socklen_t *length) {
    int client = accept(fd, address, length);
    if (client < 0)
        return client;
    if (set_nonblocking(client, 0) < 0) {
        int e = errno;
        close(client);
        errno = e;
        return -1;
    }
    return client;
}
/* Main and worker jointly own each job until it is harvested or cancelled.
   Cancellation shuts down the socket but leaves close() to its owner. An
   uninterruptible kernel connect can finish later without touching freed
   session state. The global limit includes cancelled jobs still in kernel. */
int tr_connect_workers;
#define MAX_CONNECT_WORKERS 32
static pthread_mutex_t connect_registry_lock = PTHREAD_MUTEX_INITIALIZER;
static connect_job *connect_registry[MAX_CONNECT_WORKERS];
static int connect_job_register(connect_job *j) {
    int slot = -1;
    pthread_mutex_lock(&connect_registry_lock);
    for (int i = 0; i < MAX_CONNECT_WORKERS; i++) {
        connect_job *other = connect_registry[i];
        if (other && other->ip == j->ip && other->port == j->port) {
            pthread_mutex_unlock(&connect_registry_lock);
            errno = EALREADY;
            return -1;
        }
        if (!other && slot < 0)
            slot = i;
    }
    if (slot < 0) {
        pthread_mutex_unlock(&connect_registry_lock);
        errno = EAGAIN;
        return -1;
    }
    connect_registry[slot] = j;
    __atomic_add_fetch(&tr_connect_workers, 1, __ATOMIC_RELEASE);
    pthread_mutex_unlock(&connect_registry_lock);
    return 0;
}
static void connect_job_unregister(connect_job *j) {
    pthread_mutex_lock(&connect_registry_lock);
    for (int i = 0; i < MAX_CONNECT_WORKERS; i++)
        if (connect_registry[i] == j) {
            connect_registry[i] = NULL;
            __atomic_sub_fetch(&tr_connect_workers, 1, __ATOMIC_RELEASE);
            break;
        }
    pthread_mutex_unlock(&connect_registry_lock);
}
int64_t tr_connect_clock(void) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (int64_t)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}
static void connect_job_free(connect_job *j) {
    pthread_mutex_destroy(&j->lock);
    free(j);
}
static void *connect_worker(void *arg) {
    connect_job *j = arg;
    struct sockaddr_in sa;
    portalAddress4(&sa, j->ip, j->port);
    int64_t began = tr_connect_clock(), end = began + 10000;
    int r = connect(j->fd, (struct sockaddr *)&sa, sizeof sa), e = r < 0 ? errno : 0;
    if (r < 0 && (e == EINPROGRESS || e == EINTR || e == EALREADY || e == EAGAIN || e == EWOULDBLOCK)) {
        while (tr_connect_clock() < end) {
            pthread_mutex_lock(&j->lock);
            int cancel = j->cancelled;
            pthread_mutex_unlock(&j->lock);
            if (cancel) {
                e = ECANCELED;
                break;
            }
            struct pollfd p = {j->fd, POLLOUT, 0};
            int ready = poll(&p, 1, 100);
            if (ready < 0) {
                if (errno == EINTR)
                    continue;
                e = errno;
                break;
            }
            if (!ready)
                continue;
            socklen_t len = sizeof e;
            e = 0;
            if (getsockopt(j->fd, SOL_SOCKET, SO_ERROR, &e, &len) < 0)
                e = errno;
            if (!e && !(p.revents & POLLOUT))
                e = ENOTCONN;
            break;
        }
        if (e == EINPROGRESS || e == EINTR || e == EALREADY || e == EAGAIN || e == EWOULDBLOCK)
            e = ETIMEDOUT;
    }
    pthread_mutex_lock(&j->lock);
    connect_job_unregister(j);
    j->error = e;
    j->elapsed = tr_connect_clock() - began;
    j->done = 1;
    if (j->cancelled && j->fd >= 0) {
        close(j->fd);
        j->fd = -1;
    }
    int destroy = !j->owner;
    pthread_mutex_unlock(&j->lock);
    if (destroy)
        connect_job_free(j);
    return NULL;
}
connect_job *tr_connect_job_start(int fd, uint32_t ip, uint16_t port) {
    connect_job *j = calloc(1, sizeof *j);
    if (!j) {
        close(fd);
        errno = ENOMEM;
        return NULL;
    }
    pthread_mutex_init(&j->lock, NULL);
    j->fd = fd;
    j->owner = 1;
    j->ip = ip;
    j->port = port;
    if (connect_job_register(j) < 0) {
        int e = errno;
        close(fd);
        connect_job_free(j);
        errno = e;
        return NULL;
    }
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&attr, 128 * 1024);
    pthread_t thread;
    int e = pthread_create(&thread, &attr, connect_worker, j);
    pthread_attr_destroy(&attr);
    if (e) {
        connect_job_unregister(j);
        close(fd);
        connect_job_free(j);
        errno = e;
        return NULL;
    }
    return j;
}
void tr_connect_job_cancel(connect_job *j) {
    pthread_mutex_lock(&j->lock);
    j->cancelled = 1;
    j->owner = 0;
    int done = j->done;
    if (j->fd >= 0) {
        shutdown(j->fd, SHUT_RDWR);
        if (done) {
            close(j->fd);
            j->fd = -1;
        }
    }
    pthread_mutex_unlock(&j->lock);
    if (done)
        connect_job_free(j);
}
/* Returns 0 pending, 1 complete; completed sockets transfer to caller. */
int tr_connect_job_take(connect_job *j, int *fd, int *error, int64_t *elapsed) {
    pthread_mutex_lock(&j->lock);
    if (!j->done) {
        pthread_mutex_unlock(&j->lock);
        return 0;
    }
    *fd = j->fd;
    *error = j->error;
    *elapsed = j->elapsed;
    j->fd = -1;
    j->owner = 0;
    pthread_mutex_unlock(&j->lock);
    connect_job_free(j);
    return 1;
}
void tr_no_sigpipe(int fd) {
#ifdef SO_NOSIGPIPE
    int yes = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof yes);
#else
    (void)fd;
#endif
    int rx = 256 * 1024, tx = 64 * 1024, nodelay = 1;
    int rr = setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &rx, sizeof rx), re = rr < 0 ? errno : 0;
    int sr = setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &tx, sizeof tx), se = sr < 0 ? errno : 0;
    int nr = setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof nodelay), ne = nr < 0 ? errno : 0;
    if (__sync_bool_compare_and_swap(&tr_session_current()->ctx_socket_tuning_logged, 0, 1)) {
        socklen_t n = sizeof rx;
        int actual_rx = -1, actual_tx = -1;
        getsockopt(fd, SOL_SOCKET, SO_RCVBUF, &actual_rx, &n);
        n = sizeof tx;
        getsockopt(fd, SOL_SOCKET, SO_SNDBUF, &actual_tx, &n);
        LOG("TCP buffers: receive=%d (target %d, errno %d), send=%d (target %d, errno %d); TCP_NODELAY errno=%d",
            actual_rx, rx, re, actual_tx, tx, se, ne);
    }
}
ssize_t tr_sock_send(int fd, const void *b, size_t n) {
#ifdef MSG_NOSIGNAL
    return send(fd, b, n, MSG_NOSIGNAL | MSG_DONTWAIT);
#else
    return send(fd, b, n, MSG_DONTWAIT);
#endif
}
/* Waits for fd readiness in short slices so quit requests are honoured. 1 ready, 0 timeout, -1 error/quit. */
int tr_wait_fd(int fd, short events, int timeout_ms) {
    int64_t end = tr_now_ms() + timeout_ms;
    for (;;) {
        if (tr_quitting())
            return -1;
        int64_t left = end - tr_now_ms();
        if (left <= 0)
            return 0;
        struct pollfd p = {fd, events, 0};
        int r = poll(&p, 1, left > 250 ? 250 : (int)left);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (r > 0)
            return 1;
    }
}
/* TCP connect with timeout, using an isolated worker in compatibility mode. */
int tr_tcp_open(uint32_t ip, uint16_t port, int timeout_ms, int *err) {
    *err = 0;
    int fd = tr_nb_socket(AF_INET, SOCK_STREAM);
    if (fd < 0) {
        *err = errno;
        return -1;
    }
    tr_no_sigpipe(fd);
    if (socket_compat) {
        char address[24];
        tr_addr_str(address, ip, port);
        connect_job *j = tr_connect_job_start(fd, ip, port);
        if (!j) {
            *err = errno;
            return -1;
        }
        LOG("TCP %s: compatibility connect worker started (deadline %dms)", address, timeout_ms);
        int64_t end = tr_now_ms() + timeout_ms, elapsed = 0;
        while (!tr_quitting() && tr_now_ms() < end) {
            if (tr_connect_job_take(j, &fd, err, &elapsed)) {
                LOG("TCP %s: connect completed in %lldms: " EFMT, address, (long long)elapsed, EARG(*err));
                if (*err) {
                    close(fd);
                    return -1;
                }
                return fd;
            }
            tr_sleep_ms(20);
        }
        tr_connect_job_cancel(j);
        *err = tr_quitting() ? ECANCELED : ETIMEDOUT;
        LOG("TCP %s: connect worker cancelled: " EFMT, address, EARG(*err));
        return -1;
    }
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof sa);
    portalAddress4(&sa, ip, port);
    if (connect(fd, (struct sockaddr *)&sa, sizeof sa) < 0) {
        if (errno != EINPROGRESS && errno != EINTR && errno != EALREADY && errno != EWOULDBLOCK && errno != EAGAIN) {
            *err = errno;
            close(fd);
            return -1;
        }
        int w = tr_wait_fd(fd, POLLOUT, timeout_ms);
        if (w <= 0) {
            *err = w == 0 ? ETIMEDOUT : EINTR;
            close(fd);
            return -1;
        }
        int e = 0;
        socklen_t el = sizeof e;
        if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &e, &el) < 0)
            e = errno;
        if (e) {
            *err = e;
            close(fd);
            return -1;
        }
    }
    return fd;
}
int tr_send_wait(int fd, const void *b, size_t n, int timeout_ms) {
    const uint8_t *p = b;
    int64_t end = tr_now_ms() + timeout_ms;
    while (n) {
        ssize_t k = tr_sock_send(fd, p, n);
        if (k > 0) {
            p += k;
            n -= k;
            continue;
        }
        if (k < 0 && (errno == EAGAIN || errno == EINTR)) {
            int64_t left = end - tr_now_ms();
            if (left <= 0 || tr_wait_fd(fd, POLLOUT, (int)left) <= 0)
                return -1;
            continue;
        }
        return -1;
    }
    return 0;
}
