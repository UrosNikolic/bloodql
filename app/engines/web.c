// A small HTTP client. It never follows a redirect, since that could take what it sends somewhere nobody chose.
#include "web.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

void web_push(Buf *b, const char *data, size_t len) {
    if (b->len + len + 1 > b->cap) {
        b->cap = (b->len + len + 1) * 2;
        b->data = realloc(b->data, b->cap);
        if (!b->data) abort();
    }
    if (len) memcpy(b->data + b->len, data, len);
    b->len += len;
    b->data[b->len] = 0;
}

void web_say(Buf *b, const char *text) { web_push(b, text, strlen(text)); }

bool web_here(const char *host) { return strcmp(host, "localhost") == 0 || strcmp(host, "127.0.0.1") == 0; }

bool web_near(const char *host) {
    if (web_here(host)) return true;
    unsigned a, b, c, d;
    char end;
    // Only an address in numbers says for sure where it is.
    if (sscanf(host, "%3u.%3u.%3u.%3u%c", &a, &b, &c, &d, &end) != 4 || a > 255 || b > 255 || c > 255 || d > 255) return false;
    return a == 10 || a == 127 || (a == 172 && b >= 16 && b < 32) || (a == 192 && b == 168);
}

bool web_plain(const char *host) {
    if (!*host || strlen(host) > 253) return false;
    for (const char *p = host; *p; p++) if (!isalnum((unsigned char)*p) && *p != '.' && *p != '-') return false;
    return true;
}

bool web_address(const char *url, Address *a) {
    memset(a, 0, sizeof *a);
    a->tls = strncmp(url, "https://", 8) == 0;
    if (!a->tls && strncmp(url, "http://", 7) != 0) return false;
    const char *from = url + (a->tls ? 8 : 7), *path = from + strcspn(from, "/?#");
    size_t n = (size_t)(path - from);
    const char *colon = memchr(from, ':', n);
    size_t name = colon ? (size_t)(colon - from) : n;
    snprintf(a->port, sizeof a->port, "%s", a->tls ? "443" : "80");
    if (name >= sizeof a->host) return false;
    memcpy(a->host, from, name);
    if (colon) {
        size_t digits = n - name - 1;
        if (digits == 0 || digits > 5 || strspn(colon + 1, "0123456789") < digits) return false;
        memcpy(a->port, colon + 1, digits);
        a->port[digits] = 0;
        a->own_port = true;
    }
    for (const char *p = path; *p; p++) if ((unsigned char)*p <= ' ' || *p == 0x7f) return false;
    a->path = path;
    a->path_len = strcspn(path, "#");
    return web_plain(a->host);
}

bool web_line(Wire *w, char *out, size_t room) {
    size_t n = 0;
    char c;
    while (wire_some(w, &c, 1) == 1) {
        if (c == '\n') {
            if (n && out[n - 1] == '\r') n--;
            out[n] = 0;
            return true;
        }
        if (n + 1 >= room) return false;
        out[n++] = c;
    }
    return false;
}

bool web_reach(Wire *w, Session *s, const char *host, const char *port, bool tls, Result *r) {
    char target[600];
    snprintf(target, sizeof target, "host='%s' port='%s' sslmode='verify-full' sslrootcert='system'", host, port);
    pthread_mutex_lock(&s->lock);
    free(s->target);
    s->target = copy_text(target);
    pthread_mutex_unlock(&s->lock);
    if (!wire_open(w, s, port, r)) return false;
    if (tls && !wire_encrypt(w, s, r)) { wire_close(w); return false; }
    return true;
}

// The value of a header when the line holds that one, or null.
static const char *header(const char *line, const char *name) {
    size_t n = strlen(name);
    if (strncasecmp(line, name, n) != 0 || line[n] != ':') return NULL;
    line += n + 1;
    return line + strspn(line, " \t");
}

bool web_ask(Web *web, const Address *a, const char *more, const char *body) {
    Buf b = { 0 };
    char head[120], line[8192];
    web_say(&b, body ? "POST " : "GET ");
    if (*a->path != '/') web_say(&b, "/");
    web_push(&b, a->path, a->path_len);
    web_say(&b, " HTTP/1.1\r\nHost: ");
    web_say(&b, a->host);
    if (a->own_port) { web_say(&b, ":"); web_say(&b, a->port); }
    web_say(&b, "\r\nUser-Agent: BloodQL\r\nConnection: close\r\n");
    web_say(&b, more);
    if (body) {
        snprintf(head, sizeof head, "Content-Type: application/json\r\nContent-Length: %zu\r\n", strlen(body));
        web_say(&b, head);
    }
    web_say(&b, "\r\n");
    if (body) web_say(&b, body);
    web->code = 0;
    bool sent = wire_send(&web->wire, b.data, b.len);
    // The headers may hold a key.
    memset(b.data, 0, b.len);
    free(b.data);
    while (sent && web_line(&web->wire, line, sizeof line)) {
        int code = 0;
        if (sscanf(line, "HTTP/%*d.%*d %d", &code) != 1) return false;
        web->pieces = web->sized = web->over = web->events = false;
        web->left = 0;
        web->wait = 0;
        bool whole = false;
        while (web_line(&web->wire, line, sizeof line)) {
            if (!*line) { whole = true; break; }
            const char *is;
            if ((is = header(line, "Content-Length"))) { web->sized = true; web->left = strtoull(is, NULL, 10); }
            else if ((is = header(line, "Transfer-Encoding"))) web->pieces = strcasestr(is, "chunked") != NULL;
            else if ((is = header(line, "Content-Type"))) web->events = strncasecmp(is, "text/event-stream", 17) == 0;
            else if ((is = header(line, "Retry-After"))) web->wait = (uint32_t)strtoul(is, NULL, 10);
        }
        if (!whole) return false;
        // An answer such as "100 Continue" is not the last one.
        if (code < 200) continue;
        web->code = code;
        if (web->pieces) { web->sized = false; web->left = 0; }
        if (web->sized && web->left == 0) web->over = true;
        return true;
    }
    return false;
}

size_t web_some(Web *web, char *out, size_t room) {
    if (web->over || room == 0) return 0;
    if (web->pieces && web->left == 0) {
        char line[256], *end;
        if (!web_line(&web->wire, line, sizeof line)) { web->over = true; return 0; }
        web->left = strtoull(line, &end, 16);
        if (end == line || web->left == 0) { web->over = true; return 0; }
    }
    if ((web->pieces || web->sized) && room > web->left) room = (size_t)web->left;
    size_t n = wire_some(&web->wire, out, room);
    if (n == 0) { web->over = true; return 0; }
    if (web->pieces || web->sized) {
        web->left -= n;
        if (web->left == 0 && web->sized) web->over = true;
        // Every piece ends with an empty line.
        char line[8];
        if (web->left == 0 && web->pieces && !web_line(&web->wire, line, sizeof line)) web->over = true;
    }
    return n;
}

bool web_idle(const Web *web) { return web->wire.from == web->wire.to && !(web->wire.ssl && SSL_pending(web->wire.ssl) > 0); }
