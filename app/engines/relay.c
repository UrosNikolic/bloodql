// A way through a SOCKS5 or HTTP proxy. It listens on this computer only and passes on what comes, so every engine and
// every program for backups goes the same way without knowing about it.
#include "relay.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

enum { PATIENCE = 10000 };

struct Relay {
    bool http;
    char proxy[256], proxy_port[8], user[256], password[256], host[256], port[8];
    int listener, wake[2];
    // The connection that showed that the way is open is used by whoever comes first.
    _Atomic int first;
    _Atomic uint32_t users;
};

static void leave(Relay *r) {
    if (atomic_fetch_sub(&r->users, 1) != 1) return;
    int first = atomic_exchange(&r->first, -1);
    if (first >= 0) close(first);
    close(r->wake[0]);
    for (volatile char *p = r->password; *p; p++) *p = 0;
    free(r);
}

static bool all_of(int fd, char *data, size_t len, bool out) {
    while (len) {
        struct pollfd p = { .fd = fd, .events = out ? POLLOUT : POLLIN };
        int ready = poll(&p, 1, PATIENCE);
        if (ready < 0 && errno == EINTR) continue;
        if (ready <= 0) return false;
        ssize_t n = out ? send(fd, data, len, MSG_NOSIGNAL) : recv(fd, data, len, 0);
        if (n < 0 && (errno == EINTR || errno == EAGAIN)) continue;
        if (n <= 0) return false;
        data += n;
        len -= (size_t)n;
    }
    return true;
}

static int dial(const Relay *r, char *why, size_t room) {
    struct addrinfo want = { .ai_socktype = SOCK_STREAM }, *list = NULL;
    int bad = getaddrinfo(r->proxy, r->proxy_port, &want, &list), fd = -1, last = 0;
    if (bad) { snprintf(why, room, "Could not find the proxy %s. %s.", r->proxy, gai_strerror(bad)); return -1; }
    for (struct addrinfo *a = list; a && fd < 0; a = a->ai_next) {
        fd = socket(a->ai_family, SOCK_STREAM, 0);
        if (fd < 0) { last = errno; continue; }
        fcntl(fd, F_SETFD, FD_CLOEXEC);
        fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
        last = 0;
        if (connect(fd, a->ai_addr, a->ai_addrlen) != 0) {
            last = errno;
            if (last == EINPROGRESS) {
                struct pollfd p = { .fd = fd, .events = POLLOUT };
                socklen_t n = sizeof last;
                if (poll(&p, 1, PATIENCE) <= 0) last = ETIMEDOUT;
                else if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &last, &n) != 0) last = errno;
            }
        }
        if (last) { close(fd); fd = -1; }
    }
    freeaddrinfo(list);
    if (fd < 0) { snprintf(why, room, "Could not connect to the proxy %s on port %s. %s.", r->proxy, r->proxy_port, strerror(last)); return -1; }
    int on = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
    setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &on, sizeof on);
    return fd;
}

static bool socks(const Relay *r, int fd, char *why, size_t room) {
    unsigned char b[600];
    bool named = *r->user;
    const char *lost = "The proxy hung up. It may not be a SOCKS5 proxy.";
    unsigned char hello[] = { 5, named ? 2 : 1, 0, 2 };
    if (!all_of(fd, (char *)hello, named ? 4 : 3, true) || !all_of(fd, (char *)b, 2, false) || b[0] != 5) { snprintf(why, room, "%s", lost); return false; }
    if (b[1] == 2 && named) {
        size_t u = strlen(r->user), p = strlen(r->password), n = 0;
        b[n++] = 1;
        b[n++] = (unsigned char)u;
        memcpy(b + n, r->user, u); n += u;
        b[n++] = (unsigned char)p;
        memcpy(b + n, r->password, p); n += p;
        bool ok = all_of(fd, (char *)b, n, true) && all_of(fd, (char *)b, 2, false);
        if (!ok || b[1] != 0) { snprintf(why, room, ok ? "The proxy does not know this user and password." : "%s", lost); return false; }
    } else if (b[1] != 0) { snprintf(why, room, named ? "The proxy wants another way to sign in." : "The proxy wants a user and a password."); return false; }
    // The proxy looks the name up, since only it may know the names over there.
    size_t h = strlen(r->host), n = 0;
    b[n++] = 5; b[n++] = 1; b[n++] = 0;
    if (inet_pton(AF_INET, r->host, b + n + 1) == 1) { b[n] = 1; n += 5; }
    else if (inet_pton(AF_INET6, r->host, b + n + 1) == 1) { b[n] = 4; n += 17; }
    else { b[n++] = 3; b[n++] = (unsigned char)h; memcpy(b + n, r->host, h); n += h; }
    unsigned port = (unsigned)atoi(r->port);
    b[n++] = (unsigned char)(port >> 8);
    b[n++] = (unsigned char)port;
    if (!all_of(fd, (char *)b, n, true) || !all_of(fd, (char *)b, 4, false)) { snprintf(why, room, "%s", lost); return false; }
    static const char *const no[] = { "", "It failed.", "Its rules do not allow it.", "It cannot reach that network.", "It cannot reach that server.", "The server refused it.", "The server did not answer in time.", "It cannot do this.", "It does not take this kind of address." };
    if (b[1]) { snprintf(why, room, "The proxy could not connect to %s on port %s. %s", r->host, r->port, b[1] < sizeof no / sizeof *no ? no[b[1]] : "It does not say why."); return false; }
    size_t rest = b[3] == 1 ? 6 : b[3] == 4 ? 18 : 0;
    if (!rest) { if (!all_of(fd, (char *)b, 1, false)) return false; rest = (size_t)b[0] + 2; }
    if (!all_of(fd, (char *)b, rest, false)) { snprintf(why, room, "%s", lost); return false; }
    return true;
}

static void base64(char *out, const char *text) {
    static const char set[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const unsigned char *p = (const unsigned char *)text;
    size_t n = strlen(text);
    for (; n; p += 3) {
        unsigned v = (unsigned)p[0] << 16 | (n > 1 ? (unsigned)p[1] << 8 : 0) | (n > 2 ? p[2] : 0);
        *out++ = set[v >> 18];
        *out++ = set[v >> 12 & 63];
        *out++ = n > 1 ? set[v >> 6 & 63] : '=';
        *out++ = n > 2 ? set[v & 63] : '=';
        n = n > 3 ? n - 3 : 0;
        if (!n) break;
    }
    *out = 0;
}

static bool http(const Relay *r, int fd, char *why, size_t room) {
    char ask[1800], sign[800] = "", both[520], code[720];
    bool six = strchr(r->host, ':') != NULL;
    if (*r->user) {
        snprintf(both, sizeof both, "%s:%s", r->user, r->password);
        base64(code, both);
        snprintf(sign, sizeof sign, "Proxy-Authorization: Basic %s\r\n", code);
    }
    int n = snprintf(ask, sizeof ask, "CONNECT %s%s%s:%s HTTP/1.1\r\nHost: %s%s%s:%s\r\n%s\r\n", six ? "[" : "", r->host, six ? "]" : "", r->port, six ? "[" : "", r->host, six ? "]" : "", r->port, sign);
    char said[4096];
    size_t len = 0;
    bool ok = all_of(fd, ask, (size_t)n, true);
    // One at a time, since what follows the answer already belongs to the database.
    while (ok && len + 1 < sizeof said) {
        ok = all_of(fd, said + len, 1, false);
        if (ok) len++;
        said[len] = 0;
        if (len >= 4 && !memcmp(said + len - 4, "\r\n\r\n", 4)) break;
    }
    int status = 0;
    if (!ok || sscanf(said, "HTTP/%*d.%*d %d", &status) != 1) { snprintf(why, room, "The proxy hung up. It may not be an HTTP proxy."); return false; }
    if (status >= 200 && status < 300) return true;
    if (status == 407) snprintf(why, room, *r->user ? "The proxy does not know this user and password." : "The proxy wants a user and a password.");
    else {
        char *line = strchr(said, ' ');
        line = line ? strchr(line + 1, ' ') : NULL;
        if (line) line[1 + strcspn(line + 1, "\r\n")] = 0;
        snprintf(why, room, "The proxy could not connect to %s on port %s. It answered %d%.80s.", r->host, r->port, status, line ? line : "");
    }
    return false;
}

static int through(const Relay *r, char *why, size_t room) {
    int fd = dial(r, why, room);
    if (fd >= 0 && !(r->http ? http(r, fd, why, room) : socks(r, fd, why, room))) { close(fd); return -1; }
    return fd;
}

typedef struct { Relay *r; int fd; } Guest;

// Passes on what comes from either side until both have finished.
static void *guest_main(void *arg) {
    Guest *g = arg;
    char why[400];
    int here = g->fd, there = atomic_exchange(&g->r->first, -1);
    // It waited for a while, and the other side may have given it up.
    char peek;
    if (there >= 0 && recv(there, &peek, 1, MSG_PEEK | MSG_DONTWAIT) == 0) { close(there); there = -1; }
    if (there < 0) there = through(g->r, why, sizeof why);
    if (there >= 0) {
        fcntl(here, F_SETFL, fcntl(here, F_GETFL) | O_NONBLOCK);
        int fds[2] = { here, there };
        enum { BLOCK = 65536 };
        char *hold[2] = { malloc(BLOCK), malloc(BLOCK) };
        if (!hold[0] || !hold[1]) abort();
        size_t from[2] = { 0, 0 }, have[2] = { 0, 0 };
        bool ended[2] = { false, false };
        for (bool ok = true; ok && !(ended[0] && ended[1] && !have[0] && !have[1]); ) {
            struct pollfd p[3] = { { .fd = here }, { .fd = there }, { .fd = g->r->wake[0], .events = POLLIN } };
            for (int i = 0; i < 2; i++) {
                if (!ended[i] && !have[i]) p[i].events |= POLLIN;
                if (have[i]) p[1 - i].events |= POLLOUT;
            }
            for (int i = 0; i < 2; i++) if (!p[i].events) p[i].fd = -1;
            if (poll(p, 3, -1) < 0) { if (errno == EINTR) continue; break; }
            // The tunnel has ended.
            if (p[2].revents) break;
            for (int i = 0; i < 2 && ok; i++) {
                if (p[i].fd >= 0 && p[i].revents && !ended[i] && !have[i]) {
                    ssize_t n = recv(fds[i], hold[i], BLOCK, 0);
                    if (n > 0) { have[i] = (size_t)n; from[i] = 0; }
                    else if (n == 0) { ended[i] = true; shutdown(fds[1 - i], SHUT_WR); }
                    else if (errno != EAGAIN && errno != EINTR) ok = false;
                }
                if (have[i]) {
                    ssize_t n = send(fds[1 - i], hold[i] + from[i], have[i], MSG_NOSIGNAL);
                    if (n > 0) { from[i] += (size_t)n; have[i] -= (size_t)n; }
                    else if (n < 0 && errno != EAGAIN && errno != EINTR) ok = false;
                }
            }
        }
        free(hold[0]);
        free(hold[1]);
        close(there);
    }
    close(here);
    leave(g->r);
    free(g);
    return NULL;
}

static bool start(void *(*what)(void *), void *arg) {
    pthread_t thread;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&attr, 256u << 10);
    bool ok = pthread_create(&thread, &attr, what, arg) == 0;
    pthread_attr_destroy(&attr);
    return ok;
}

static void *relay_main(void *arg) {
    Relay *r = arg;
    for (;;) {
        struct pollfd p[2] = { { .fd = r->listener, .events = POLLIN }, { .fd = r->wake[0], .events = POLLIN } };
        if (poll(p, 2, -1) < 0) { if (errno == EINTR) continue; break; }
        if (p[1].revents) break;
        int fd = accept(r->listener, NULL, NULL);
        if (fd < 0) continue;
        fcntl(fd, F_SETFD, FD_CLOEXEC);
        int on = 1;
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
        Guest *g = malloc(sizeof *g);
        if (!g) abort();
        *g = (Guest){ r, fd };
        atomic_fetch_add(&r->users, 1);
        if (!start(guest_main, g)) { close(fd); free(g); leave(r); }
    }
    close(r->listener);
    leave(r);
    return NULL;
}

static bool part(char *out, size_t room, const char *from, size_t len) {
    if (len >= room) return false;
    size_t n = 0;
    for (size_t i = 0; i < len; i++) {
        unsigned v;
        if (from[i] == '%' && i + 2 < len + 0 && isxdigit((unsigned char)from[i + 1]) && isxdigit((unsigned char)from[i + 2]) && sscanf(from + i + 1, "%2x", &v) == 1) { out[n++] = (char)v; i += 2; }
        else out[n++] = from[i];
    }
    out[n] = 0;
    for (size_t i = 0; i < n; i++) if ((unsigned char)out[i] < 32 || out[i] == 127) return false;
    return n > 0;
}

bool relay_is_proxy(const char *way) { return !strncmp(way, "socks5://", 9) || !strncmp(way, "socks5h://", 10) || !strncmp(way, "http://", 7); }

static bool read_way(Relay *r, const char *way) {
    r->http = way[0] == 'h';
    const char *from = strstr(way, "://") + 3, *end = from + strcspn(from, "/"), *at = NULL;
    for (const char *p = from; p < end; p++) if (*p == '@') at = p;
    if (at) {
        const char *colon = memchr(from, ':', (size_t)(at - from));
        if (!part(r->user, sizeof r->user, from, (size_t)((colon ? colon : at) - from))) return false;
        if (colon && !*r->password && !part(r->password, sizeof r->password, colon + 1, (size_t)(at - colon - 1))) return false;
        from = at + 1;
    }
    const char *colon = NULL, *stop = end;
    if (*from == '[') {
        const char *close = memchr(from, ']', (size_t)(end - from));
        if (!close) return false;
        if (close[1] == ':') colon = close + 1;
        from++;
        stop = close;
    } else {
        for (const char *p = from; p < end; p++) if (*p == ':') colon = p;
        if (colon) stop = colon;
    }
    if (colon) {
        size_t n = (size_t)(end - colon - 1);
        if (!n || n > 5 || strspn(colon + 1, "0123456789") < n) return false;
        memcpy(r->proxy_port, colon + 1, n);
    } else strcpy(r->proxy_port, r->http ? "3128" : "1080");
    return part(r->proxy, sizeof r->proxy, from, (size_t)(stop - from));
}

Relay *relay_open(const char *way, const char *password, const char *host, const char *port, int *local, char *why, size_t room) {
    Relay *r = calloc(1, sizeof *r);
    if (!r) abort();
    r->first = -1;
    r->users = 1;
    r->listener = r->wake[0] = r->wake[1] = -1;
    snprintf(r->password, sizeof r->password, "%s", password);
    snprintf(why, room, "The proxy is not written as socks5://host:1080 or http://host:3128.");
    if (!read_way(r, way) || strlen(host) >= sizeof r->host || strlen(port) >= sizeof r->port) { leave(r); return NULL; }
    strcpy(r->host, host);
    strcpy(r->port, port);
    int fd = through(r, why, room);
    if (fd < 0) { leave(r); return NULL; }
    r->first = fd;
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    socklen_t n = sizeof a;
    r->listener = socket(AF_INET, SOCK_STREAM, 0);
    fcntl(r->listener, F_SETFD, FD_CLOEXEC);
    if (r->listener < 0 || pipe(r->wake) != 0 || bind(r->listener, (struct sockaddr *)&a, sizeof a) != 0 || listen(r->listener, 16) != 0 || getsockname(r->listener, (struct sockaddr *)&a, &n) != 0) {
        snprintf(why, room, "No port is free on this computer. %s.", strerror(errno));
        if (r->listener >= 0) close(r->listener);
        if (r->wake[1] >= 0) close(r->wake[1]);
        leave(r);
        return NULL;
    }
    fcntl(r->wake[0], F_SETFD, FD_CLOEXEC);
    fcntl(r->wake[1], F_SETFD, FD_CLOEXEC);
    *local = ntohs(a.sin_port);
    atomic_fetch_add(&r->users, 1);
    if (!start(relay_main, r)) { close(r->listener); leave(r); relay_close(r); return NULL; }
    return r;
}

void relay_close(Relay *r) {
    if (!r) return;
    // Everybody who waits on the other end sees it close.
    close(r->wake[1]);
    leave(r);
}
