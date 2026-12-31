// Asks the router to forward the listening port so that peers outside the home network can connect to us.
// NAT-PMP (RFC 6886) is tried first, then UPnP IGD. Only TCP is mapped: the engine does not use uTP.
#include "internal.h"

#define PORTMAP_LEASE_S 3600u
#define PORTMAP_STEP_MS 400
#define PORTMAP_RETRY_S 60
#define SSDP_ADDRESS "239.255.255.250"
#define SSDP_PORT 1900
#define NATPMP_PORT 5351
#define PORTMAP_NAME "BitTorrent"

enum { MAP_NONE = 0, MAP_NATPMP, MAP_UPNP };

typedef struct {
    int kind;
    uint32_t gateway, local;
    uint16_t natpmp_port;
    uint16_t internal, external;
    uint32_t lease;
    // UPnP control endpoint
    uint32_t control_ip;
    uint16_t control_port;
    char control_host[64];
    char control_path[256];
    char service[96];
} mapping_t;

// The thread has its own stop flag, raised before the swarm's quit flag, because the swarm's wait helpers give up
// as soon as that one is set and the mapping must still be released afterwards.
void tr_portmap_request_stop(void) {
    __atomic_store_n(&portmap_stop, 1, __ATOMIC_RELEASE);
}
static int stopping(void) {
    return __atomic_load_n(&portmap_stop, __ATOMIC_ACQUIRE);
}

static uint16_t be16(const uint8_t *p) {
    return (uint16_t)(p[0] << 8 | p[1]);
}
static void put16(uint8_t *p, uint16_t v) {
    p[0] = v >> 8;
    p[1] = v;
}

// Test hooks. On the console the router is found automatically; host builds only map ports when pointed at
// a (fake) router so that tests never send packets to a real one.
static int endpoint_from_env(const char *name, uint32_t *ip, uint16_t *port) {
#ifdef PORTAL_HOST
    const char *v = getenv(name);
    if (!v)
        return 0;
    char host[64];
    unsigned p = 0;
    if (sscanf(v, "%63[^:]:%u", host, &p) != 2 || p > 65535)
        return 0;
    struct in_addr a;
    if (inet_pton(AF_INET, host, &a) != 1)
        return 0;
    *ip = a.s_addr;
    *port = (uint16_t)p;
    return 1;
#else
    (void)name;
    (void)ip;
    (void)port;
    return 0;
#endif
}

int tr_portmap_enabled(void) {
#ifdef PORTAL_HOST
    return getenv("PORTAL_TORRENT_NATPMP") || getenv("PORTAL_TORRENT_SSDP");
#else
    return 1;
#endif
}

// One datagram out, one back. Returns the reply length, 0 on timeout, -1 on error.
static int udp_exchange(uint32_t ip, uint16_t port, const void *req, size_t rl, uint8_t *rsp, size_t cap,
                        int timeout_ms, int want_multicast_reply) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0)
        return -1;
    struct sockaddr_in sa;
    portalAddress4(&sa, ip, port);
    int n = -1;
    if (!want_multicast_reply && connect(fd, (struct sockaddr *)&sa, sizeof sa))
        goto out;
    if (want_multicast_reply ? sendto(fd, req, rl, 0, (struct sockaddr *)&sa, sizeof sa) != (ssize_t)rl
                             : send(fd, req, rl, 0) != (ssize_t)rl)
        goto out;
    struct pollfd pf = {fd, POLLIN, 0};
    int w;
    do {
        w = poll(&pf, 1, timeout_ms);
    } while (w < 0 && errno == EINTR);
    if (w <= 0) {
        n = w == 0 ? 0 : -1;
        goto out;
    }
    n = (int)recv(fd, rsp, cap, 0);
out:
    close(fd);
    return n;
}

// The address this host uses to reach the given peer; routers want it as the internal client.
static uint32_t local_address_toward(uint32_t ip, uint16_t port) {
    uint32_t local = 0;
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0)
        return 0;
    struct sockaddr_in sa;
    portalAddress4(&sa, ip, port ? port : 9);
    if (!connect(fd, (struct sockaddr *)&sa, sizeof sa)) {
        socklen_t l = sizeof sa;
        if (!getsockname(fd, (struct sockaddr *)&sa, &l))
            local = sa.sin_addr.s_addr;
    }
    close(fd);
    return local;
}

/* ---------------- NAT-PMP ---------------- */

// lease 0 removes the mapping. Returns 0 when the router granted (or removed) it.
static int natpmp_map(mapping_t *m, uint32_t lease, int tries) {
    uint8_t req[12] = {0, 2}; // version 0, map TCP
    put16(req + 4, m->internal);
    put16(req + 6, m->external ? m->external : m->internal);
    put32(req + 8, lease);
    for (int i = 0; i < tries && (!lease || !stopping()); i++) {
        uint8_t rsp[32];
        int n = udp_exchange(m->gateway, m->natpmp_port, req, sizeof req, rsp, sizeof rsp, PORTMAP_STEP_MS << i, 0);
        if (n < 0)
            return -1;
        if (n == 0)
            continue;
        if (n < 16 || rsp[0] != 0 || rsp[1] != 130) // 128 + opcode
            return -1;
        if (be16(rsp + 2) != 0) {
            LOG("Port mapping: NAT-PMP refused (result %u)", (unsigned)be16(rsp + 2));
            return -1;
        }
        if (lease) {
            m->external = be16(rsp + 10);
            m->lease = be32(rsp + 12);
        }
        return 0;
    }
    return -1;
}

/* ---------------- UPnP IGD ---------------- */

static const char *find_ci(const char *h, const char *needle) {
    size_t n = strlen(needle);
    for (; *h; h++)
        if (tr_ci_eq(h, needle, n))
            return h;
    return NULL;
}

// Copies the text between <tag> and </tag>, starting the search at from.
static const char *xml_text(const char *from, const char *tag, char *out, size_t cap) {
    char open[48], close_[48];
    snprintf(open, sizeof open, "<%s>", tag);
    snprintf(close_, sizeof close_, "</%s>", tag);
    const char *a = strstr(from, open);
    if (!a)
        return NULL;
    a += strlen(open);
    const char *b = strstr(a, close_);
    if (!b || (size_t)(b - a) >= cap)
        return NULL;
    memcpy(out, a, (size_t)(b - a));
    out[b - a] = 0;
    return b + strlen(close_);
}

static int ssdp_locate(uint32_t ip, uint16_t port, char *location, size_t cap) {
    static const char search[] = "M-SEARCH * HTTP/1.1\r\nHOST: " SSDP_ADDRESS ":1900\r\nMAN: \"ssdp:discover\"\r\n"
                                 "MX: 1\r\nST: urn:schemas-upnp-org:device:InternetGatewayDevice:1\r\n\r\n";
    uint8_t rsp[1024];
    for (int i = 0; i < 2 && !stopping(); i++) {
        int n = udp_exchange(ip, port, search, sizeof search - 1, rsp, sizeof rsp - 1, 1500, 1);
        if (n < 0)
            return -1;
        if (n == 0)
            continue;
        rsp[n] = 0;
        const char *l = find_ci((const char *)rsp, "\r\nlocation:");
        if (!l)
            continue;
        l += 11;
        while (*l == ' ')
            l++;
        size_t k = strcspn(l, "\r\n");
        if (k >= cap)
            return -1;
        memcpy(location, l, k);
        location[k] = 0;
        return 0;
    }
    return -1;
}

// Reads the device description and records which control URL manages WAN connections.
static int upnp_describe(const char *location, mapping_t *m) {
    uint8_t *body = NULL;
    size_t blen = 0;
    char why[96];
    int status = tr_http_raw(location, -1, &body, &blen, why, sizeof why, 0);
    if (status != 200 || !body) {
        free(body);
        return -1;
    }
    char *xml = realloc(body, blen + 1);
    if (!xml) {
        free(body);
        return -1;
    }
    xml[blen] = 0;
    int rc = -1;
    const char *p = xml;
    char type[96], ctl[256];
    while ((p = xml_text(p, "serviceType", type, sizeof type))) {
        if (!strstr(type, ":WANIPConnection:") && !strstr(type, ":WANPPPConnection:"))
            continue;
        if (!xml_text(p, "controlURL", ctl, sizeof ctl))
            break;
        char host[64];
        uint16_t port = 80;
        const char *path = ctl;
        if (!strncmp(ctl, "http://", 7)) {
            if (tr_split_url(ctl, "http://", host, sizeof host, &port, 80, &path))
                break;
        } else if (tr_split_url(location, "http://", host, sizeof host, &port, 80, NULL)) {
            break;
        }
        struct in_addr a;
        if (inet_pton(AF_INET, host, &a) != 1)
            break; // gateways are addressed by IP; this also keeps us from following a hostile name
        m->control_ip = a.s_addr;
        m->control_port = port;
        snprintf(m->control_host, sizeof m->control_host, "%s", host);
        snprintf(m->control_path, sizeof m->control_path, "%s%s", path[0] == '/' ? "" : "/", path);
        snprintf(m->service, sizeof m->service, "%s", type);
        rc = 0;
        break;
    }
    free(xml);
    return rc;
}

// Sends one SOAP action. Returns the HTTP status or -1.
static int soap_call(const mapping_t *m, const char *action, const char *args) {
    char body[1100], req[1600];
    int bl = snprintf(body, sizeof body,
                      "<?xml version=\"1.0\"?>\r\n<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
                      "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body>"
                      "<u:%s xmlns:u=\"%s\">%s</u:%s></s:Body></s:Envelope>\r\n",
                      action, m->service, args, action);
    int rl = snprintf(req, sizeof req,
                      "POST %s HTTP/1.1\r\nHost: %s:%u\r\nContent-Type: text/xml; charset=\"utf-8\"\r\n"
                      "Content-Length: %d\r\nSOAPAction: \"%s#%s\"\r\nConnection: close\r\n\r\n%s",
                      m->control_path, m->control_host, m->control_port, bl, m->service, action, body);
    if (bl < 0 || rl < 0 || (size_t)rl >= sizeof req)
        return -1;
    int err = 0;
    int fd = tr_tcp_open(m->control_ip, m->control_port, 2000, &err);
    if (fd < 0)
        return -1;
    int status = -1;
    if (tr_send_wait(fd, req, (size_t)rl, 2000) == 0) {
        char rsp[256];
        size_t got = 0;
        while (got < sizeof rsp - 1 && tr_wait_fd(fd, POLLIN, 2000) > 0) {
            ssize_t k = recv(fd, rsp + got, sizeof rsp - 1 - got, 0);
            if (k <= 0)
                break;
            got += (size_t)k;
            if (got >= 12)
                break; // the status line is all we need
        }
        rsp[got] = 0;
        unsigned s;
        if (sscanf(rsp, "HTTP/%*s %u", &s) == 1)
            status = (int)s;
    }
    close(fd);
    return status;
}

static int upnp_map(mapping_t *m, uint32_t lease) {
    char local[24], args[700];
    struct in_addr a = {m->local};
    inet_ntop(AF_INET, &a, local, sizeof local);
    unsigned ext = m->external ? m->external : m->internal;
    if (lease) {
        snprintf(args, sizeof args,
                 "<NewRemoteHost></NewRemoteHost><NewExternalPort>%u</NewExternalPort><NewProtocol>TCP</NewProtocol>"
                 "<NewInternalPort>%u</NewInternalPort><NewInternalClient>%s</NewInternalClient>"
                 "<NewEnabled>1</NewEnabled><NewPortMappingDescription>" PORTMAP_NAME "</NewPortMappingDescription>"
                 "<NewLeaseDuration>%u</NewLeaseDuration>",
                 ext, (unsigned)m->internal, local, lease);
        int s = soap_call(m, "AddPortMapping", args);
        if (s != 200) {
            LOG("Port mapping: UPnP AddPortMapping failed (HTTP %d)", s);
            return -1;
        }
        m->external = (uint16_t)ext;
        m->lease = lease;
        return 0;
    }
    snprintf(args, sizeof args,
             "<NewRemoteHost></NewRemoteHost><NewExternalPort>%u</NewExternalPort><NewProtocol>TCP</NewProtocol>", ext);
    return soap_call(m, "DeletePortMapping", args) == 200 ? 0 : -1;
}

/* ---------------- thread ---------------- */

static int open_mapping(mapping_t *m, uint16_t port) {
    memset(m, 0, sizeof *m);
    m->internal = port;
    uint32_t ip = 0;
    uint16_t pmp_port = NATPMP_PORT;
    int have_gateway = endpoint_from_env("PORTAL_TORRENT_NATPMP", &ip, &pmp_port) || !tr_platform_gateway(&ip);
    if (have_gateway) {
        m->kind = MAP_NATPMP;
        m->gateway = ip;
        m->natpmp_port = pmp_port;
        m->local = local_address_toward(ip, pmp_port);
        if (!natpmp_map(m, PORTMAP_LEASE_S, 3))
            return MAP_NATPMP;
    }
    uint32_t sip = inet_addr(SSDP_ADDRESS);
    uint16_t sport = SSDP_PORT;
    endpoint_from_env("PORTAL_TORRENT_SSDP", &sip, &sport);
    char location[256];
    if (stopping() || ssdp_locate(sip, sport, location, sizeof location) || upnp_describe(location, m))
        return MAP_NONE;
    m->kind = MAP_UPNP;
    m->local = local_address_toward(m->control_ip, m->control_port);
    if (!m->local || upnp_map(m, PORTMAP_LEASE_S))
        return MAP_NONE;
    return MAP_UPNP;
}

static int renew_mapping(mapping_t *m) {
    return m->kind == MAP_NATPMP ? natpmp_map(m, PORTMAP_LEASE_S, 3) : upnp_map(m, PORTMAP_LEASE_S);
}

static void close_mapping(mapping_t *m) {
    if (m->kind == MAP_NATPMP)
        natpmp_map(m, 0, 1);
    else if (m->kind == MAP_UPNP)
        upnp_map(m, 0);
}

void *tr_portmap_thread(void *arg) {
    tr_session_bind((torrent_session *)arg);
    pthread_mutex_lock(&st_lock);
    uint16_t port = (uint16_t)listen_port;
    pthread_mutex_unlock(&st_lock);
    if (!port)
        return NULL;
    mapping_t m;
    int kind = open_mapping(&m, port);
    if (kind == MAP_NONE) {
        LOG("Port mapping: no NAT-PMP or UPnP router answered; forward TCP %u on the router to accept incoming peers",
            (unsigned)port);
        return NULL;
    }
    LOG("Port mapping: %s forwards external TCP %u to this device (lease %us)", kind == MAP_NATPMP ? "NAT-PMP" : "UPnP",
        (unsigned)m.external, (unsigned)m.lease);
    if (m.external && m.external != port) {
        pthread_mutex_lock(&st_lock);
        listen_port = m.external; // trackers and peers must be told the port the outside world sees
        pthread_mutex_unlock(&st_lock);
    }
    int64_t next = tr_now_ms() + (int64_t)(m.lease ? m.lease : PORTMAP_LEASE_S) * 500;
    while (!stopping()) {
        tr_sleep_ms(250);
        if (tr_now_ms() < next)
            continue;
        if (renew_mapping(&m)) {
            LOG("Port mapping: renewal failed; retrying in %ds", PORTMAP_RETRY_S);
            next = tr_now_ms() + PORTMAP_RETRY_S * 1000LL;
        } else {
            /* Lease 0 is a permanent mapping, not one that has to be renewed on every pass. */
            next = tr_now_ms() + (int64_t)(m.lease ? m.lease : PORTMAP_LEASE_S) * 500;
        }
    }
    close_mapping(&m);
    LOG("Port mapping: released");
    return NULL;
}
