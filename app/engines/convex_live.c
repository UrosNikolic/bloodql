// Hears from Convex when the documents of a table change, over a web socket, the way the apps that people build with it
// do. What changed is not told, only that something did, and the app then reads the page that it shows again.
#include "convex.h"

#include <openssl/crypto.h>
#include <openssl/rand.h>
#include <poll.h>
#include <time.h>
#include <unistd.h>

// The server says something every few seconds, so a longer silence means that the line is dead.
enum { SILENCE = 45, LONGEST_WAIT = 16, MOST_SAID = 16 << 20 };

// What one table gave the last time. The server sends a number that is another one after every change.
typedef struct { Table *table; uint64_t was; bool known; } Heard;

typedef struct {
    Convex *c;
    Session *s;
    Wire *wire;
    Heard *all;
    uint32_t count;
} Ear;

static int64_t seconds(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec;
}

static bool over(Session *s) {
    pthread_mutex_lock(&s->lock);
    bool stop = s->cancelled || s->closing;
    pthread_mutex_unlock(&s->lock);
    return stop;
}

// Sends one message. Everything that goes to a server is mixed with four bytes that nobody can guess.
static bool utter(Ear *e, uint8_t kind, const char *data, size_t len) {
    uint8_t head[14] = { (uint8_t)(0x80 | kind) };
    size_t n = 2;
    if (len < 126) head[1] = (uint8_t)(0x80 | len);
    else if (len < 65536) { head[1] = 0x80 | 126; head[2] = (uint8_t)(len >> 8); head[3] = (uint8_t)len; n = 4; }
    else { head[1] = 0x80 | 127; for (int i = 0; i < 8; i++) head[2 + i] = (uint8_t)((uint64_t)len >> (56 - 8 * i)); n = 10; }
    uint8_t *mask = head + n;
    if (RAND_bytes(mask, 4) != 1) return false;
    n += 4;
    char *mixed = malloc(len + 1);
    if (!mixed) abort();
    for (size_t i = 0; i < len; i++) mixed[i] = (char)(data[i] ^ mask[i % 4]);
    bool ok = wire_send(e->wire, head, n) && (!len || wire_send(e->wire, mixed, len));
    OPENSSL_cleanse(mixed, len);
    free(mixed);
    return ok;
}

// Waits until there is something to read. False when it is time to stop or the line is dead.
static bool wait_for(Ear *e) {
    for (int64_t until = seconds() + SILENCE; seconds() < until;) {
        if (over(e->s)) return false;
        if (e->wire->from < e->wire->to || (e->wire->ssl && SSL_pending(e->wire->ssl) > 0)) return true;
        struct pollfd p = { .fd = e->wire->fd, .events = POLLIN };
        if (poll(&p, 1, 200) > 0) return true;
    }
    return false;
}

// Reads one whole message, and answers what only asks whether somebody is still there. False when the line is over.
static bool take(Ear *e, Buf *out) {
    out->len = 0;
    for (;;) {
        uint8_t head[2], more[8];
        if (!wait_for(e) || !wire_exactly(e->wire, head, 2)) return false;
        uint64_t len = head[1] & 127;
        int extra = len == 126 ? 2 : len == 127 ? 8 : 0, kind = head[0] & 15;
        if (extra) {
            if (!wire_exactly(e->wire, more, (size_t)extra)) return false;
            len = 0;
            for (int i = 0; i < extra; i++) len = len << 8 | more[i];
        }
        // A server never mixes what it says.
        if (head[1] & 128 || len > MOST_SAID || out->len + len > MOST_SAID) return false;
        if (kind >= 8) {
            char small[126];
            if (len > 125 || (len && !wire_exactly(e->wire, small, len))) return false;
            if (kind == 8) return false;
            if (kind == 9 && !utter(e, 10, small, len)) return false;
            continue;
        }
        size_t had = out->len;
        char piece[4096];
        for (uint64_t left = len; left;) {
            size_t n = left < sizeof piece ? (size_t)left : sizeof piece;
            if (!wire_exactly(e->wire, piece, n)) return false;
            web_push(out, piece, n);
            left -= n;
        }
        if (had == 0 && len == 0) web_push(out, "", 0);
        if (head[0] & 128) return true;
    }
}

// Turns the connection into a web socket. The status of the answer, or zero when none came.
static int shake(Ear *e) {
    const Address *a = &e->c->service.address;
    unsigned char raw[16], key[25];
    if (RAND_bytes(raw, sizeof raw) != 1) return 0;
    EVP_EncodeBlock(key, raw, sizeof raw);
    Buf b = { 0 };
    convex_say(&b, "GET /api/1.31.0/sync HTTP/1.1\r\nHost: %s%s%s\r\nUser-Agent: BloodQL\r\nConnection: Upgrade\r\nUpgrade: websocket\r\n"
               "Sec-WebSocket-Version: 13\r\nSec-WebSocket-Key: %s\r\n\r\n", a->host, a->own_port ? ":" : "", a->own_port ? a->port : "", (char *)key);
    bool sent = wire_send(e->wire, b.data, b.len);
    free(b.data);
    char line[8192];
    int code = 0;
    if (!sent || !web_line(e->wire, line, sizeof line) || sscanf(line, "HTTP/1.1 %3d", &code) != 1) return 0;
    while (web_line(e->wire, line, sizeof line)) if (!*line) return code;
    return 0;
}

static bool subscribe(Ear *e) {
    unsigned char id[16];
    if (RAND_bytes(id, sizeof id) != 1) return false;
    id[6] = (id[6] & 15) | 64;
    id[8] = (id[8] & 63) | 128;
    char name[37], *p = name;
    for (int i = 0; i < 16; i++) p += sprintf(p, "%s%02x", i == 4 || i == 6 || i == 8 || i == 10 ? "-" : "", id[i]);
    Buf hello = { 0 }, asks = { 0 };
    convex_say(&hello, "{\"type\":\"Connect\",\"sessionId\":\"%s\",\"connectionCount\":0,\"lastCloseReason\":null,\"clientTs\":%lld}", name, (long long)time(NULL) * 1000);
    bool ok = utter(e, 1, hello.data, hello.len);
    free(hello.data);
    // The key is written into room that is there already, so no copy of it stays behind.
    Buf who = { .data = malloc(strlen(e->s->password) * 6 + 200), .cap = strlen(e->s->password) * 6 + 200 };
    if (!who.data) abort();
    web_say(&who, "{\"type\":\"Authenticate\",\"tokenType\":\"Admin\",\"value\":");
    convex_text(&who, e->s->password);
    web_say(&who, ",\"baseVersion\":0}");
    ok = ok && utter(e, 1, who.data, who.len);
    OPENSSL_cleanse(who.data, who.len);
    free(who.data);
    web_say(&asks, "{\"type\":\"ModifyQuerySet\",\"baseVersion\":0,\"newVersion\":1,\"modifications\":[");
    for (uint32_t i = 0; i < e->count; i++) {
        const Table *t = e->all[i].table;
        convex_say(&asks, "%s{\"type\":\"Add\",\"queryId\":%u,\"udfPath\":\"%s\",\"args\":[{", i ? "," : "", i,
                   t->files ? "_system/frontend/fileStorageV2:numFiles" : t->system ? "_system/cli/tableData" : "_system/cli/queryTable");
        if (t->files) {
            web_say(&asks, "\"componentId\":");
            convex_text(&asks, t->component);
        } else {
            web_say(&asks, t->system ? "\"table\":" : "\"tableName\":");
            convex_text(&asks, t->name);
            // Of the scheduled functions only the newest ones are watched, since the others are done.
            if (t->system) web_say(&asks, ",\"order\":\"desc\",\"paginationOpts\":{\"numItems\":50,\"cursor\":null}");
        }
        web_say(&asks, "}]");
        if (t->path && *t->path && !t->files) { web_say(&asks, ",\"componentPath\":"); convex_text(&asks, t->path); }
        web_say(&asks, "}");
    }
    web_say(&asks, "]}");
    ok = ok && utter(e, 1, asks.data, asks.len);
    free(asks.data);
    return ok;
}

static void changed(Ear *e, uint32_t i, uint64_t now) {
    Heard *one = &e->all[i];
    bool news = one->known && one->was != now;
    one->known = true;
    one->was = now;
    if (news) session_signal(e->s, 'n', one->table->as);
}

static uint64_t sum_of(Json v) {
    uint64_t h = 14695981039346656037u;
    for (const char *p = v.p; p < v.end; p++) h = (h ^ (unsigned char)*p) * 1099511628211u;
    return h;
}

// Listens until the line is over. True when that is for good, with the reason in `r`.
static bool listen_on(Ear *e, bool *heard, Result *r) {
    static const char *const names[] = { "type", "modifications", "error", "partNumber" };
    static const char *const parts[] = { "type", "queryId", "value", "errorMessage" };
    Buf said = { 0 };
    bool done = false;
    while (!done && take(e, &said)) {
        Json v = { said.data, said.data + said.len }, f[4];
        if (!json_fields(&v, names, f, 4)) break;
        if (json_is(f[0], "FatalError") || json_is(f[0], "AuthError")) {
            char *why = json_string(f[2]);
            service_say(&e->c->service, r, BQL_ERROR, json_is(f[0], "AuthError") ? "28P01" : "", why && *why ? why : "@ does not tell what changes.");
            free(why);
            done = true;
        } else if (json_is(f[0], "Transition") && json_into(&f[1], '[')) {
            while (json_more(&f[1], ']')) {
                Json one = json_next(&f[1]), g[4];
                if (!json_fields(&one, parts, g, 4) || !g[1].p) continue;
                unsigned long i = strtoul(g[1].p, NULL, 10);
                if (i >= e->count) continue;
                // A table that cannot be watched is a reason to stop, since nobody would ever hear from it.
                if (json_is(g[0], "QueryFailed")) {
                    char *why = json_string(g[3]);
                    service_say(&e->c->service, r, BQL_ERROR, "", why && *why ? why : "@ does not tell when this table changes.");
                    free(why);
                    done = true;
                    break;
                }
                if (json_is(g[0], "QueryUpdated")) {
                    // From here on somebody listens, which the window says.
                    if (!*heard) session_signal(e->s, 'd', "on");
                    *heard = true;
                    changed(e, (uint32_t)i, sum_of(g[2]));
                }
            }
        // One that is too long for a single message is a change in any case.
        } else if (json_is(f[0], "TransitionChunk") && f[3].p && *f[3].p == '0') for (uint32_t i = 0; i < e->count; i++) changed(e, i, e->all[i].was + 1);
    }
    free(said.data);
    return done;
}

void convex_hear(Convex *c, Request *q, Result *r) {
    Ear e = { .c = c, .s = c->session, .wire = &c->service.web.wire, .count = q->statements };
    e.all = calloc(e.count + 1, sizeof *e.all);
    if (!e.all) abort();
    bool ok = true;
    for (uint32_t i = 0; ok && i < e.count; i++) {
        const char *name = q->list[i].params ? q->list[i].values[0] : NULL;
        e.all[i].table = name ? convex_table(c, name) : NULL;
        // It may have been made after this session looked.
        if (name && !e.all[i].table) {
            for (uint32_t k = 0; k < i; k++) e.all[k].table = NULL;
            ok = convex_look(c, r);
            for (uint32_t k = 0; ok && k <= i; k++) e.all[k].table = convex_table(c, q->list[k].values[0]);
        }
        if (ok && !e.all[i].table) ok = service_fail(r, BQL_ERROR, "42P01", "There is no such table any more.");
    }
    int wait = 1;
    while (ok && !over(e.s)) {
        bool heard = false;
        Result *try = result_new();
        service_disconnect(e.s, &c->service);
        if (service_reach(e.s, &c->service, false, try)) {
            wire_patience(e.wire, 10);
            int code = shake(&e);
            if (code == 101) ok = !(subscribe(&e) && listen_on(&e, &heard, r));
            // An older server of one's own, or something in between that lets no such line through.
            else if (code >= 400 && code < 500) ok = service_say(&c->service, r, BQL_ERROR, "", "@ let no line through that stays open, so changes only show after Refresh.");
        }
        result_drop(try);
        // The line ends when a computer sleeps or changes its network, and a server ends it too now and then.
        if (heard) { wait = 1; if (ok) session_signal(e.s, 'w', "off"); }
        for (int i = 0; ok && i < wait * 5 && !over(e.s); i++) usleep(200000);
        if (wait < LONGEST_WAIT) wait *= 2;
    }
    service_disconnect(e.s, &c->service);
    if (ok) { r->status = BQL_CANCELLED; result_fail(r, BQL_CANCELLED, "Stopped."); }
    free(e.all);
}
