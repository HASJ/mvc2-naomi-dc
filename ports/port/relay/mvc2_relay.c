/*
 * mvc2_relay.c  A relay for netplay hosts (the protocol is in port/net/net_relay.h): each host gets a UDP port of
 * its own, which its room code names, and the relay passes packets between that port and the host, so that
 * neither player sees the other's address. It reads nothing but its own headers and logs no addresses.
 *
 *   mvc2-relay [--port 7100] [--ports 40000-40999] [--most 256] [--per-address 4] [--rate 65536]
 *
 * --port: the hosts' port. --ports: the places' ports. --most: places at once. --per-address: places one address
 * may hold. --rate: bytes a second a host, and each of its senders, may pass (a match needs about 10 KB).
 */

#ifdef _WIN32
#define _CRT_RAND_S
#include <winsock2.h>
#include <ws2tcpip.h>
#define poll WSAPoll
typedef SOCKET SOCK;
#define BAD_SOCK INVALID_SOCKET
#define close_sock closesocket
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
typedef int SOCK;
#define BAD_SOCK (-1)
#define close_sock close
#endif
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "net_relay.h"

#define SENDERS 8
#define PACKET_MOST 1400
#define IDLE_MS 60000.0
#define OPEN_MS 10000.0     /* a place its host never took up (a spoofed OPEN's) */
#define REPORT_MS 600000.0

/* bytes a second, each way: the host's to its senders, and each sender's own, so that one sender's flood holds up
   only itself */
typedef struct {
    double second;
    long passed;
} RATE;

typedef struct {
    struct sockaddr_in at;
    uint16_t uses;
    int on;
    double seen;
    RATE rate;
} SENDER;

typedef struct {
    SOCK fd;
    uint16_t port;
    struct sockaddr_in host;
    unsigned char nonce[8], secret[8];
    int live;           /* the host has shown it got the secret: nothing goes to it before */
    int locked;         /* the one sender let through, or -1 */
    double host_seen;
    RATE rate;          /* the host's */
    SENDER from[SENDERS];
} PLACE;

static PLACE* places;
static int most = 256, per_address = 4, port_lo = 40000, port_hi = 40999;
static long rate = 65536;
static SOCK hosts_fd = BAD_SOCK;
static volatile sig_atomic_t stop;
static unsigned long opened, refused_full;

static double now_ms(void) {
#ifdef _WIN32
    return (double)GetTickCount64();
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
#endif
}

static int random_bytes(unsigned char* p, int n) {
#ifdef _WIN32
    while (n > 0) {
        unsigned v;
        if (rand_s(&v) != 0) {
            return 0;
        }
        for (int i = 0; i < 4 && n > 0; i++, n--) {
            *p++ = (unsigned char)(v >> 8 * i);
        }
    }
    return 1;
#else
    FILE* f = fopen("/dev/urandom", "rb");
    int ok = f != NULL && fread(p, 1, (size_t)n, f) == (size_t)n;
    if (f != NULL) {
        fclose(f);
    }
    return ok;
#endif
}

static SOCK open_udp(unsigned short port) {
    struct sockaddr_in a;
    SOCK s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == BAD_SOCK) {
        return BAD_SOCK;
    }
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(s, (struct sockaddr*)&a, sizeof a) != 0) {
        close_sock(s);
        return BAD_SOCK;
    }
#ifdef _WIN32
    {
        u_long on = 1;
        BOOL off = FALSE;
        DWORD got;
        ioctlsocket(s, FIONBIO, &on);
        /* an ICMP "port unreachable" would otherwise fail the next read */
        WSAIoctl(s, _WSAIOW(IOC_VENDOR, 12), &off, sizeof off, NULL, 0, &got, NULL, NULL);
    }
#else
    fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
#endif
    return s;
}

static int same(const struct sockaddr_in* a, const struct sockaddr_in* b) {
    return a->sin_addr.s_addr == b->sin_addr.s_addr && a->sin_port == b->sin_port;
}

static void send_udp(SOCK s, const unsigned char* p, int n, const struct sockaddr_in* to) {
    sendto(s, (const char*)p, n, 0, (const struct sockaddr*)to, sizeof *to);
}

/* bytes this second: 0 past the rate */
static int within(RATE* r, int n, double t) {
    if (t - r->second >= 1000) {
        r->second = t;
        r->passed = 0;
    }
    if (r->passed + n > rate) {
        return 0;
    }
    r->passed += n;
    return 1;
}

static void place_close(PLACE* p) {
    if (p->fd != BAD_SOCK) {
        close_sock(p->fd);
    }
    memset(p, 0, sizeof *p);
    p->fd = BAD_SOCK;
}

/* a host's place by its address and secret */
static PLACE* place_of(const struct sockaddr_in* from, const unsigned char* secret) {
    int i;
    for (i = 0; i < most; i++) {
        if (places[i].fd != BAD_SOCK && same(&places[i].host, from) && memcmp(places[i].secret, secret, 8) == 0) {
            return &places[i];
        }
    }
    return NULL;
}

static void given(const PLACE* p) {
    unsigned char g[RELAY_GIVEN_SIZE];
    memcpy(g, "MV2R", 4);
    g[4] = RELAY_GIVEN;
    g[5] = RELAY_VERSION;
    memcpy(g + 6, p->nonce, 8);
    g[14] = (unsigned char)(p->port >> 8), g[15] = (unsigned char)p->port;
    memcpy(g + 16, p->secret, 8);
    send_udp(hosts_fd, g, RELAY_GIVEN_SIZE, &p->host);
}

static void open_place(const unsigned char* q, const struct sockaddr_in* from, double t) {
    int i, held = 0, free_at = -1, tries;
    for (i = 0; i < most; i++) {
        if (places[i].fd == BAD_SOCK) {
            free_at = free_at < 0 ? i : free_at;
        } else if (places[i].host.sin_addr.s_addr == from->sin_addr.s_addr) {
            if (same(&places[i].host, from) && memcmp(places[i].nonce, q + 6, 8) == 0) {
                given(&places[i]);      /* its answer was lost */
                return;
            }
            held++;
        }
    }
    if (held >= per_address || free_at < 0) {
        refused_full++;
        return;
    }
    for (tries = 0; tries < 32; tries++) {
        unsigned char r[2];
        unsigned short port;
        SOCK s;
        if (!random_bytes(r, 2)) {
            return;
        }
        port = (unsigned short)(port_lo + (r[0] << 8 | r[1]) % (port_hi - port_lo + 1));
        for (i = 0; i < most && !(places[i].fd != BAD_SOCK && places[i].port == port); i++) {
        }
        if (i < most || (s = open_udp(port)) == BAD_SOCK) {
            continue;
        }
        PLACE* p = &places[free_at];
        memset(p, 0, sizeof *p);
        p->fd = s;
        p->port = port;
        p->host = *from;
        p->locked = -1;
        p->host_seen = t;
        memcpy(p->nonce, q + 6, 8);
        if (!random_bytes(p->secret, 8)) {
            place_close(p);
            return;
        }
        opened++;
        given(p);
        return;
    }
}

/* the hosts' port: OPEN, SEND, KEEP, LOCK, CLOSE */
static void from_host(const unsigned char* q, int n, const struct sockaddr_in* from, double t) {
    PLACE* p;
    if (n < 5 || memcmp(q, "MV2R", 4) != 0) {
        return;
    }
    if (q[4] == RELAY_OPEN) {
        if (n == RELAY_OPEN_SIZE && q[5] == RELAY_VERSION) {
            open_place(q, from, t);
        }
        return;
    }
    if (n < RELAY_SECRET_HEAD || (p = place_of(from, q + 5)) == NULL) {
        return;
    }
    p->host_seen = t;
    p->live = 1;
    if (q[4] == RELAY_SEND && n > RELAY_SEND_HEAD && n - RELAY_SEND_HEAD <= PACKET_MOST) {
        unsigned id = (unsigned)(q[13] << 8 | q[14]), slot = id % SENDERS;
        SENDER* s = &p->from[slot];
        if (s->on && s->uses == id / SENDERS && (p->locked < 0 || p->locked == (int)slot) &&
            within(&p->rate, n - RELAY_SEND_HEAD, t)) {
            send_udp(p->fd, q + RELAY_SEND_HEAD, n - RELAY_SEND_HEAD, &s->at);
        }
    } else if (q[4] == RELAY_LOCK && n == RELAY_SECRET_HEAD + 2) {
        unsigned id = (unsigned)(q[13] << 8 | q[14]), slot = id % SENDERS;
        if (p->from[slot].on && p->from[slot].uses == id / SENDERS) {
            int i;
            p->locked = (int)slot;
            for (i = 0; i < SENDERS; i++) {
                p->from[i].on = i == (int)slot;
            }
        }
    } else if (q[4] == RELAY_CLOSE && n == RELAY_SECRET_HEAD) {
        place_close(p);
    }
}

/* a place's port: a sender's packet, to the host with its id */
static void from_sender(PLACE* p, const unsigned char* q, int n, const struct sockaddr_in* from, double t) {
    unsigned char b[RELAY_FROM_HEAD + PACKET_MOST];
    int i, slot = -1, old = 0;
    if (!p->live || n <= 0 || n > PACKET_MOST) {
        return;
    }
    for (i = 0; i < SENDERS; i++) {
        if (p->from[i].on && same(&p->from[i].at, from)) {
            slot = i;
            break;
        }
        if (!p->from[i].on || (p->from[old].on && p->from[i].seen < p->from[old].seen)) {
            old = i;
        }
    }
    if (slot < 0) {
        if (p->locked >= 0) {
            return;
        }
        slot = old;
        p->from[slot].at = *from;
        p->from[slot].on = 1;
        p->from[slot].uses = (uint16_t)((p->from[slot].uses + 1) % (65536 / SENDERS));
        memset(&p->from[slot].rate, 0, sizeof p->from[slot].rate);
    }
    if (!within(&p->from[slot].rate, n, t)) {
        return;
    }
    p->from[slot].seen = t;
    unsigned id = (unsigned)p->from[slot].uses * SENDERS + (unsigned)slot;
    memcpy(b, "MV2R", 4);
    b[4] = RELAY_FROM;
    b[5] = (unsigned char)(id >> 8), b[6] = (unsigned char)id;
    memcpy(b + RELAY_FROM_HEAD, q, (size_t)n);
    send_udp(hosts_fd, b, RELAY_FROM_HEAD + n, &p->host);
}

static void read_all(SOCK s, PLACE* p, double t) {
    unsigned char q[2048];
    int k;
    for (k = 0; k < 64; k++) {
        struct sockaddr_in from;
        socklen_t size = sizeof from;
        int n = (int)recvfrom(s, (char*)q, sizeof q, 0, (struct sockaddr*)&from, &size);
        if (n < 0) {
            return;
        }
        if (size != sizeof from || from.sin_family != AF_INET) {
            continue;
        }
        if (p == NULL) {
            from_host(q, n, &from, t);
        } else {
            from_sender(p, q, n, &from, t);
            if (p->fd == BAD_SOCK) {
                return;
            }
        }
    }
}

static void on_signal(int s) {
    (void)s;
    stop = 1;
}

static int arg_int(const char* s, int lo, int hi, int* out) {
    char* end;
    long v = strtol(s, &end, 10);
    if (*end != 0 || v < lo || v > hi) {
        return 0;
    }
    *out = (int)v;
    return 1;
}

int main(int argc, char** argv) {
    int port = 7100, i, r = 0;
    double last_report;
    struct pollfd* fds;
    int* who;
    for (i = 1; i < argc; i++) {
        int v = 0, ok = i + 1 < argc;
        if (ok && strcmp(argv[i], "--port") == 0) {
            ok = arg_int(argv[++i], 1, 65535, &port);
        } else if (ok && strcmp(argv[i], "--ports") == 0) {
            ok = sscanf(argv[++i], "%d-%d", &port_lo, &port_hi) == 2 && port_lo >= 1 && port_hi <= 65535 &&
                 port_lo <= port_hi;
        } else if (ok && strcmp(argv[i], "--most") == 0) {
            ok = arg_int(argv[++i], 1, 4096, &most);
        } else if (ok && strcmp(argv[i], "--per-address") == 0) {
            ok = arg_int(argv[++i], 1, 4096, &per_address);
        } else if (ok && strcmp(argv[i], "--rate") == 0) {
            ok = arg_int(argv[++i], 1024, 1 << 30, &v);
            rate = v;
        } else {
            ok = 0;
        }
        if (!ok) {
            fprintf(stderr, "usage: mvc2-relay [--port 7100] [--ports 40000-40999] [--most 256] "
                            "[--per-address 4] [--rate 65536]\n");
            return 2;
        }
    }
#ifdef _WIN32
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
#else
    signal(SIGPIPE, SIG_IGN);
#endif
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    places = calloc((size_t)most, sizeof *places);
    fds = calloc((size_t)most + 1, sizeof *fds);
    who = calloc((size_t)most + 1, sizeof *who);
    if (places == NULL || fds == NULL || who == NULL) {
        fprintf(stderr, "mvc2-relay: out of memory\n");
        return 1;
    }
    for (i = 0; i < most; i++) {
        places[i].fd = BAD_SOCK;
    }
    if ((hosts_fd = open_udp((unsigned short)port)) == BAD_SOCK) {
        fprintf(stderr, "mvc2-relay: UDP port %d could not be opened\n", port);
        return 1;
    }
    printf("mvc2-relay: hosts on UDP %d, places on %d-%d, %d at most\n", port, port_lo, port_hi, most);
    fflush(stdout);
    last_report = now_ms();
    while (!stop) {
        int n = 0;
        double t;
        fds[n].fd = hosts_fd, fds[n].events = POLLIN, who[n++] = -1;
        for (i = 0; i < most; i++) {
            if (places[i].fd != BAD_SOCK) {
                fds[n].fd = places[i].fd, fds[n].events = POLLIN, who[n++] = i;
            }
        }
        if (poll(fds, (unsigned)n, 1000) < 0) {
            continue;
        }
        t = now_ms();
        for (i = 0; i < n; i++) {
            if (fds[i].revents & (POLLIN | POLLERR)) {
                if (who[i] < 0) {
                    read_all(hosts_fd, NULL, t);
                } else if (places[who[i]].fd == fds[i].fd) {
                    read_all(places[who[i]].fd, &places[who[i]], t);
                }
            }
        }
        for (i = 0; i < most; i++) {
            PLACE* p = &places[i];
            int k;
            if (p->fd == BAD_SOCK) {
                continue;
            }
            if (t - p->host_seen > (p->live ? IDLE_MS : OPEN_MS)) {
                place_close(p);
                continue;
            }
            for (k = 0; k < SENDERS; k++) {
                if (p->from[k].on && k != p->locked && t - p->from[k].seen > IDLE_MS) {
                    p->from[k].on = 0;
                }
            }
        }
        if (t - last_report >= REPORT_MS) {
            int open = 0;
            for (i = 0; i < most; i++) {
                open += places[i].fd != BAD_SOCK;
            }
            printf("mvc2-relay: %d places open, %lu opened, %lu refused (full)\n", open, opened, refused_full);
            fflush(stdout);
            last_report = t;
        }
    }
    for (i = 0; i < most; i++) {
        place_close(&places[i]);
    }
    close_sock(hosts_fd);
    return r;
}
