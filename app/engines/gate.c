// Agents over HTTP, for this computer only. Every agent gets a program of its own behind this, the same one that others
// start themselves, so nothing about what agents may do is decided here. This only looks at the token and passes lines on.
#include "engine.h"
#include "process.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <openssl/crypto.h>
#include <openssl/rand.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

enum {
    MOST_HEAD = 32 * 1024, MOST_BODY = 4 * 1000 * 1000, MOST_ANSWER = 64 * 1000 * 1000,
    MOST_AGENTS = 32, MOST_CALLERS = 64,
    // How long an agent may be silent, and a caller between two requests or in the middle of one.
    IDLE_S = 2 * 3600, CALLER_S = 60, REQUEST_S = 20,
    // After this long an answer is on its way as events, so nobody in between gives up while a person decides.
    SOON_MS = 4000, STILL_MS = 10000,
};

int64_t bql_program(uint8_t *out, size_t cap);

typedef struct {
    char id[33];
    Pipes at;
    // How many requests hold it. It is only ended when nobody does.
    int held;
    bool gone;
    time_t last;
    // One message at a time, since every line that goes in gives one line back.
    pthread_mutex_t turn;
    char *text;
    size_t len, cap;
} Agent;

typedef struct {
    int fd;
    char head[MOST_HEAD + 1];
    size_t have;
    // The request that was read.
    char method[8], path[256], session[40], token[200], host[256], origin[256];
    bool events, ends, pieces, sized;
    size_t body;
} Caller;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static Agent *agents[MOST_AGENTS];
static int callers;
static char token[128], own[4096];

static void agent_free(Agent *a) {
    end_pipes(&a->at);
    pthread_mutex_destroy(&a->turn);
    free(a->text);
    free(a);
}

// Takes an agent off the list. With `lock` held.
static Agent *unlisted(int i) {
    Agent *a = agents[i];
    agents[i] = NULL;
    a->gone = true;
    return a->held == 0 ? a : NULL;
}

static void agent_drop(Agent *a) {
    pthread_mutex_lock(&lock);
    Agent *over = --a->held == 0 && a->gone ? a : NULL;
    a->last = time(NULL);
    pthread_mutex_unlock(&lock);
    if (over) agent_free(over);
}

static void agent_end(Agent *a) {
    pthread_mutex_lock(&lock);
    for (int i = 0; i < MOST_AGENTS; i++) if (agents[i] == a) (void)unlisted(i);
    pthread_mutex_unlock(&lock);
}

static bool agent_gone(Agent *a) {
    pthread_mutex_lock(&lock);
    bool gone = a->gone;
    pthread_mutex_unlock(&lock);
    return gone;
}

static Agent *agent_find(const char *id) {
    Agent *found = NULL;
    pthread_mutex_lock(&lock);
    for (int i = 0; i < MOST_AGENTS; i++) if (agents[i] && strcmp(agents[i]->id, id) == 0) { found = agents[i]; found->held++; }
    pthread_mutex_unlock(&lock);
    return found;
}

// A new agent, or null when all places are taken by ones that work, or the program cannot start.
static Agent *agent_new(void) {
    Agent *a = calloc(1, sizeof *a);
    if (!a) return NULL;
    unsigned char raw[16];
    if (RAND_bytes(raw, sizeof raw) != 1) { free(a); return NULL; }
    for (int i = 0; i < 16; i++) snprintf(a->id + 2 * i, 3, "%02x", raw[i]);
    pthread_mutex_init(&a->turn, NULL);
    const char *args[] = { own, "mcp", "--gate", NULL };
    a->at = start_pipes(args);
    if (a->at.pid <= 0) { agent_free(a); return NULL; }
    a->held = 1;
    a->last = time(NULL);
    Agent *old[MOST_AGENTS] = { NULL };
    pthread_mutex_lock(&lock);
    int place = -1, oldest = -1;
    for (int i = 0; i < MOST_AGENTS; i++) {
        if (agents[i] && agents[i]->held == 0 && a->last - agents[i]->last > IDLE_S) old[i] = unlisted(i);
        if (!agents[i]) place = i;
        else if (agents[i]->held == 0 && (oldest < 0 || agents[i]->last < agents[oldest]->last)) oldest = i;
    }
    if (place < 0 && oldest >= 0) { old[oldest] = unlisted(oldest); place = oldest; }
    if (place >= 0) agents[place] = a;
    pthread_mutex_unlock(&lock);
    for (int i = 0; i < MOST_AGENTS; i++) if (old[i]) agent_free(old[i]);
    if (place < 0) { agent_free(a); return NULL; }
    return a;
}

static bool send_all(int fd, const char *data, size_t len) {
    while (len) {
        ssize_t n = send(fd, data, len, 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        data += n;
        len -= (size_t)n;
    }
    return true;
}

static bool reply(Caller *c, int code, const char *more, const char *body, size_t len) {
    const char *name = code == 200 ? "OK" : code == 202 ? "Accepted" : code == 204 ? "No Content" : code == 400 ? "Bad Request" : code == 401 ? "Unauthorized" : code == 403 ? "Forbidden"
        : code == 404 ? "Not Found" : code == 405 ? "Method Not Allowed" : code == 411 ? "Length Required" : code == 413 ? "Content Too Large" : code == 431 ? "Request Header Fields Too Large" : "Service Unavailable";
    char head[512];
    char size[48] = "";
    if (code != 204) snprintf(size, sizeof size, "Content-Length: %zu\r\n", len);
    int n = snprintf(head, sizeof head, "HTTP/1.1 %d %s\r\n%s%s%s\r\n", code, name, more, size, c->ends ? "Connection: close\r\n" : "");
    return send_all(c->fd, head, (size_t)n) && (len == 0 || send_all(c->fd, body, len));
}

// A refusal in one sentence. What is left of the request is not read, so this caller is done.
static bool refuse(Caller *c, int code, const char *more, const char *why) {
    char body[400];
    int n = snprintf(body, sizeof body, "{\"jsonrpc\":\"2.0\",\"id\":null,\"error\":{\"code\":-32600,\"message\":\"%s\"}}", why);
    char all[256];
    snprintf(all, sizeof all, "Content-Type: application/json\r\n%s", more);
    c->ends = true;
    reply(c, code, all, body, (size_t)n);
    return false;
}

static int64_t now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

// Reads what comes, for as long as `until`. Zero when nothing will come any more.
static size_t some(Caller *c, char *out, size_t room, int64_t until) {
    for (;;) {
        int64_t left = until - now_ms();
        if (left <= 0) return 0;
        struct pollfd p = { .fd = c->fd, .events = POLLIN };
        int ready = poll(&p, 1, (int)left);
        if (ready < 0 && errno == EINTR) continue;
        if (ready <= 0) return 0;
        ssize_t n = recv(c->fd, out, room, 0);
        if (n < 0 && errno == EINTR) continue;
        return n > 0 ? (size_t)n : 0;
    }
}

static void word(char *out, size_t room, const char *from, size_t len) {
    while (len && (*from == ' ' || *from == '\t')) { from++; len--; }
    while (len && (from[len - 1] == ' ' || from[len - 1] == '\t')) len--;
    // One that is too long can never be the right one.
    if (len >= room) len = 0;
    memcpy(out, from, len);
    out[len] = 0;
}

static bool has_word(const char *from, size_t len, const char *want) {
    size_t n = strlen(want);
    for (size_t i = 0; i + n <= len; i++) if (strncasecmp(from + i, want, n) == 0) return true;
    return false;
}

// Reads one request up to its body. Zero is the end of this caller, and anything else but one is a refusal.
static int read_head(Caller *c) {
    int64_t until = now_ms() + CALLER_S * 1000;
    char *end = NULL;
    bool begun = c->have > 0;
    if (begun) until = now_ms() + REQUEST_S * 1000;
    for (;;) {
        c->head[c->have] = 0;
        // A zero in the head would hide what follows it.
        if (memchr(c->head, 0, c->have) && !(end = strstr(c->head, "\r\n\r\n"))) return 400;
        if ((end = strstr(c->head, "\r\n\r\n"))) break;
        if (c->have == MOST_HEAD) return 431;
        size_t n = some(c, c->head + c->have, MOST_HEAD - c->have, until);
        if (n == 0) return 0;
        c->have += n;
        if (!begun) { begun = true; until = now_ms() + REQUEST_S * 1000; }
    }
    c->method[0] = c->path[0] = c->session[0] = c->token[0] = c->host[0] = c->origin[0] = 0;
    c->events = c->ends = c->pieces = c->sized = false;
    c->body = 0;
    char *at = strstr(c->head, "\r\n");
    char *space = memchr(c->head, ' ', (size_t)(at - c->head));
    char *second = space ? memchr(space + 1, ' ', (size_t)(at - space - 1)) : NULL;
    if (!second) return 400;
    word(c->method, sizeof c->method, c->head, (size_t)(space - c->head));
    word(c->path, sizeof c->path, space + 1, (size_t)(second - space - 1));
    if (strncmp(second + 1, "HTTP/1.1", 8) != 0) c->ends = true;
    int hosts = 0, sizes = 0;
    while (at < end) {
        char *from = at + 2, *stop = strstr(from, "\r\n");
        char *colon = memchr(from, ':', (size_t)(stop - from));
        if (!colon) return 400;
        size_t name = (size_t)(colon - from), len = (size_t)(stop - colon - 1);
        const char *value = colon + 1;
#define IS(text) (name == sizeof text - 1 && strncasecmp(from, text, name) == 0)
        if (IS("host")) { word(c->host, sizeof c->host, value, len); hosts++; }
        else if (IS("origin")) { word(c->origin, sizeof c->origin, value, len); if (!c->origin[0]) strcpy(c->origin, "?"); }
        else if (IS("mcp-session-id")) { word(c->session, sizeof c->session, value, len); if (!c->session[0]) strcpy(c->session, "?"); }
        else if (IS("authorization")) {
            char all[220];
            word(all, sizeof all, value, len);
            if (strncasecmp(all, "bearer ", 7) == 0) word(c->token, sizeof c->token, all + 7, strlen(all + 7));
        }
        else if (IS("accept")) c->events = c->events || has_word(value, len, "text/event-stream");
        else if (IS("connection")) c->ends = c->ends || has_word(value, len, "close");
        else if (IS("transfer-encoding")) c->pieces = true;
        else if (IS("content-length")) {
            char number[16];
            word(number, sizeof number, value, len);
            if (!number[0] || strspn(number, "0123456789") != strlen(number)) return 400;
            c->body = strtoul(number, NULL, 10);
            c->sized = true;
            sizes++;
        }
#undef IS
        at = stop;
    }
    // Two answers to how long it is are how one request is hidden in another.
    if (hosts != 1 || sizes > 1 || (sizes && c->pieces)) return 400;
    size_t used = (size_t)(end + 4 - c->head);
    memmove(c->head, c->head + used, c->have - used);
    c->have -= used;
    return 1;
}

// Whether a name with or without a port means this computer. A page of a website can reach this address under a name of
// its own, and is stopped here.
static bool is_here(const char *host) {
    static const char *const names[] = { "127.0.0.1", "localhost", "[::1]" };
    for (int i = 0; i < 3; i++) {
        size_t n = strlen(names[i]);
        if (strncasecmp(host, names[i], n) != 0) continue;
        if (!host[n]) return true;
        if (host[n] == ':' && host[n + 1] && strspn(host + n + 1, "0123456789") == strlen(host + n + 1)) return true;
    }
    return false;
}

static bool from_here(const char *origin) {
    if (!*origin) return true;
    return (strncmp(origin, "http://", 7) == 0 && is_here(origin + 7)) || (strncmp(origin, "https://", 8) == 0 && is_here(origin + 8));
}

static bool write_line(int fd, const char *text, size_t len) {
    while (len) {
        ssize_t n = write(fd, text, len);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        text += n;
        len -= (size_t)n;
    }
    return true;
}

// Waits for the one line that answers. 1 with the line in `text`, 0 when the program is gone and -1 when the caller is.
static int answer_of(Caller *c, Agent *a, const char *more, bool *events) {
    a->len = 0;
    int64_t from = now_ms(), told = 0;
    for (;;) {
        // Somebody else may have ended this session.
        if (agent_gone(a)) return 0;
        if (a->len == a->cap) {
            if (a->cap >= MOST_ANSWER) return 0;
            a->cap = a->cap ? a->cap * 2 : 16384;
            a->text = realloc(a->text, a->cap);
            if (!a->text) abort();
        }
        struct pollfd p[2] = { { .fd = a->at.out, .events = POLLIN }, { .fd = c->fd, .events = POLLIN } };
        // Something that is already waiting says nothing about whether the caller is still there.
        int64_t next = c->events ? (*events ? told + STILL_MS : from + SOON_MS) - now_ms() : 500;
        int ready = poll(p, c->have ? 1 : 2, next < 0 ? 0 : next < 500 ? (int)next : 500);
        if (ready < 0 && errno == EINTR) continue;
        if (ready < 0) return 0;
        if (p[0].revents) {
            ssize_t n = read(a->at.out, a->text + a->len, a->cap - a->len);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return 0;
            a->len += (size_t)n;
            if (a->text[a->len - 1] == '\n') { a->len--; return 1; }
            continue;
        }
        if (p[1].revents) {
            ssize_t n = recv(c->fd, c->head, MOST_HEAD, 0);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return -1;
            c->have = (size_t)n;
            continue;
        }
        if (c->events && now_ms() >= (*events ? told + STILL_MS : from + SOON_MS)) {
            if (!*events) {
                char head[300];
                int n = snprintf(head, sizeof head, "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nCache-Control: no-cache\r\n%sConnection: close\r\n\r\n", more);
                *events = c->ends = true;
                if (!send_all(c->fd, head, (size_t)n)) return -1;
            }
            told = now_ms();
            if (!send_all(c->fd, ": waiting\n\n", 11)) return -1;
        }
    }
}

// The next `n` bytes behind the head, from what is here already first.
static bool take(Caller *c, char *out, size_t n, int64_t until) {
    while (n) {
        if (!c->have && !(c->have = some(c, c->head, MOST_HEAD, until))) return false;
        size_t part = c->have < n ? c->have : n;
        memcpy(out, c->head, part);
        memmove(c->head, c->head + part, c->have - part);
        c->have -= part;
        out += part;
        n -= part;
    }
    return true;
}

// One line of a body in pieces, without its end.
static bool take_line(Caller *c, char *out, size_t room, int64_t until) {
    for (size_t n = 0; n < room; n++) {
        if (!take(c, out + n, 1, until)) return false;
        if (out[n] == '\n') { out[n && out[n - 1] == '\r' ? n - 1 : n] = 0; return true; }
    }
    return false;
}

// Reads the body. Zero is the end of this caller, and anything else but one is a refusal.
static int read_body(Caller *c, char **body, size_t *len) {
    int64_t until = now_ms() + REQUEST_S * 1000;
    if (!c->pieces) {
        if (!c->sized) return 411;
        if (c->body > MOST_BODY) return 413;
        *body = malloc(c->body + 2);
        if (!*body) abort();
        *len = c->body;
        return take(c, *body, c->body, until) ? 1 : 0;
    }
    for (;;) {
        char line[200], *end;
        if (!take_line(c, line, sizeof line, until)) return 0;
        size_t digits = strspn(line, "0123456789abcdefABCDEF");
        if (!digits || digits > 8) return 400;
        size_t n = strtoul(line, &end, 16);
        if (*len + n > MOST_BODY) return 413;
        if (n == 0) break;
        char *more = realloc(*body, *len + n + 2);
        if (!more) abort();
        *body = more;
        if (!take(c, *body + *len, n, until)) return 0;
        *len += n;
        if (!take_line(c, line, sizeof line, until)) return 0;
        if (line[0]) return 400;
    }
    // Whatever stands between the last piece and the empty line at the end.
    for (int i = 0; i < 50; i++) { char line[1000]; if (!take_line(c, line, sizeof line, until)) return 0; if (!line[0]) return 1; }
    return 400;
}

static bool post(Caller *c) {
    char *body = NULL;
    size_t len = 0;
    int got = read_body(c, &body, &len);
    if (got != 1) {
        free(body);
        return got == 0 ? false : refuse(c, got, "", got == 411 ? "The request has to say how long it is." : got == 413 ? "This message is too long." : "This request cannot be read.");
    }
    if (len == 0) { free(body); return refuse(c, 400, "", "There is no message in this request."); }
    // One message is one line for the program behind this. In JSON a line can only end where a space would do as well.
    bool blank = true;
    for (size_t i = 0; i < len; i++) {
        if (body[i] == '\n' || body[i] == '\r' || body[i] == 0) body[i] = ' ';
        if (!isspace((unsigned char)body[i])) blank = false;
    }
    if (blank) { free(body); return refuse(c, 400, "", "There is no message in this request."); }
    body[len++] = '\n';
    Agent *a;
    if (!c->session[0]) {
        if (!memmem(body, len, "\"initialize\"", 12)) { free(body); return refuse(c, 400, "", "Start with initialize."); }
        a = agent_new();
        if (!a) { free(body); return refuse(c, 503, "", "Too many agents are working already."); }
    } else {
        a = agent_find(c->session);
        if (!a) { free(body); return refuse(c, 404, "", "This session is over. Start again with initialize."); }
    }
    char more[80];
    snprintf(more, sizeof more, "Mcp-Session-Id: %s\r\n", a->id);
    pthread_mutex_lock(&a->turn);
    bool events = false, stays = true;
    int came = agent_gone(a) || !write_line(a->at.in, body, len) ? 0 : answer_of(c, a, more, &events);
    free(body);
    if (came == 1 && events) {
        stays = send_all(c->fd, "event: message\ndata: ", 21) && send_all(c->fd, a->text, a->len) && send_all(c->fd, "\n\n", 2) && false;
    } else if (came == 1 && a->len == 0) {
        stays = reply(c, 202, more, "", 0);
    } else if (came == 1) {
        char all[140];
        snprintf(all, sizeof all, "Content-Type: application/json\r\n%s", more);
        stays = reply(c, 200, all, a->text, a->len);
    } else {
        // Somebody who went away in the middle no longer waits for a question to a person either.
        agent_end(a);
        if (came == 0 && !events) (void)refuse(c, 404, "", "This session is over. Start again with initialize.");
        stays = false;
    }
    // A large answer is not kept for the next one.
    if (a->cap > 1000 * 1000) { free(a->text); a->text = NULL; a->cap = 0; }
    pthread_mutex_unlock(&a->turn);
    agent_drop(a);
    return stays;
}

static bool one_request(Caller *c) {
    int got = read_head(c);
    if (got == 0) return false;
    if (got != 1) return refuse(c, got, "", "This request cannot be read.");
    if (!is_here(c->host) || !from_here(c->origin)) return refuse(c, 403, "", "Only programs on this computer may ask.");
    size_t n = strlen(token);
    if (strlen(c->token) != n || CRYPTO_memcmp(c->token, token, n) != 0) return refuse(c, 401, "WWW-Authenticate: Bearer\r\n", "The token is missing or wrong. bloodql mcp --http says what to use.");
    if (strcmp(c->path, "/mcp") != 0) return refuse(c, 404, "", "The address ends in /mcp.");
    if (strcmp(c->method, "POST") == 0) return post(c);
    if (strcmp(c->method, "DELETE") == 0 && c->session[0]) {
        Agent *a = agent_find(c->session);
        if (!a) return refuse(c, 404, "", "This session is over already.");
        agent_end(a);
        agent_drop(a);
        if (c->body) c->ends = true;
        return reply(c, 204, "", "", 0);
    }
    return refuse(c, 405, "Allow: POST, DELETE\r\n", "Messages come in with POST.");
}

static void *caller_main(void *arg) {
    Caller *c = arg;
    while (one_request(c) && !c->ends) {}
    // Reads what is still on its way, or the answer could be lost with it.
    shutdown(c->fd, SHUT_WR);
    char rest[4096];
    int64_t until = now_ms() + 500;
    while (some(c, rest, sizeof rest, until) > 0) {}
    close(c->fd);
    free(c);
    pthread_mutex_lock(&lock);
    callers--;
    pthread_mutex_unlock(&lock);
    return NULL;
}

// Opens the address and returns its port, or zero when it is taken. `gate_run` then answers until the program ends.
static int door = -1;

uint32_t bql_gate_open(uint32_t port) {
    door = socket(AF_INET, SOCK_STREAM, 0);
    if (door < 0) return 0;
    fcntl(door, F_SETFD, FD_CLOEXEC);
    int on = 1;
    setsockopt(door, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
    struct sockaddr_in at = { .sin_family = AF_INET, .sin_port = htons((uint16_t)port) };
    at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t len = sizeof at;
    if (port > 65535 || bind(door, (struct sockaddr *)&at, sizeof at) != 0 || listen(door, 64) != 0 || getsockname(door, (struct sockaddr *)&at, &len) != 0) {
        close(door);
        door = -1;
        return 0;
    }
    return ntohs(at.sin_port);
}

void bql_gate_run(const uint8_t *word_given, uint64_t len) {
    if (door < 0 || len < 16 || len >= sizeof token) return;
    memcpy(token, word_given, len);
    int64_t n = bql_program((uint8_t *)own, sizeof own - 1);
    if (n <= 0 || n >= (int64_t)sizeof own) return;
    own[n] = 0;
    signal(SIGPIPE, SIG_IGN);
    for (;;) {
        int fd = accept(door, NULL, NULL);
        if (fd < 0) {
            if (errno == EMFILE || errno == ENFILE) { struct timespec t = { 0, 100 * 1000 * 1000 }; nanosleep(&t, NULL); }
            else if (errno != EINTR && errno != ECONNABORTED) return;
            continue;
        }
        fcntl(fd, F_SETFD, FD_CLOEXEC);
        int on = 1;
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
        // Somebody who never reads must not hold a place for ever.
        struct timeval most = { .tv_sec = REQUEST_S };
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &most, sizeof most);
        pthread_mutex_lock(&lock);
        bool full = callers >= MOST_CALLERS;
        if (!full) callers++;
        pthread_mutex_unlock(&lock);
        Caller *c = full ? NULL : calloc(1, sizeof *c);
        pthread_t one;
        if (c) c->fd = fd;
        if (!c || pthread_create(&one, NULL, caller_main, c) != 0) {
            close(fd);
            free(c);
            if (!full) { pthread_mutex_lock(&lock); callers--; pthread_mutex_unlock(&lock); }
            continue;
        }
        pthread_detach(one);
    }
}
