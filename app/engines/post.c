// Sends the result of a schedule to a webhook or by email. Both only go to servers whose certificate
// is good, except on this computer itself, which is how the tests do it.
#include "engine.h"
#include "wire.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool here(const char *host) { return strcmp(host, "localhost") == 0 || strcmp(host, "127.0.0.1") == 0; }

// Letters, digits, dots and dashes, so a host can never add anything to a setting or a header.
static bool plain_host(const char *host) {
    if (!*host || strlen(host) > 253) return false;
    for (const char *p = host; *p; p++) if (!isalnum((unsigned char)*p) && *p != '.' && *p != '-') return false;
    return true;
}

static void push(Buf *b, const char *data, size_t len) {
    if (b->len + len + 1 > b->cap) {
        b->cap = (b->len + len + 1) * 2;
        b->data = realloc(b->data, b->cap);
        if (!b->data) abort();
    }
    memcpy(b->data + b->len, data, len);
    b->len += len;
    b->data[b->len] = 0;
}

static void say(Buf *b, const char *text) { push(b, text, strlen(text)); }

static bool nothing_open(Session *s, Result *r) {
    (void)r;
    s->conn = s;
    return true;
}
static void nothing_close(Session *s) { s->conn = NULL; }
static void nothing_cancel(Session *s) { (void)s; }

// Reads one line without its end. False when the server hung up or the line is absurdly long.
static bool line_of(Wire *w, char *out, size_t room) {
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

static bool reach(Wire *w, Session *s, const char *host, const char *port, bool tls, Result *r) {
    char target[600];
    snprintf(target, sizeof target, "host='%s' port='%s' sslmode='verify-full' sslrootcert='system'", host, port);
    free(s->target);
    s->target = copy_text(target);
    if (!wire_open(w, s, port, r)) return false;
    if (tls && !wire_encrypt(w, s, r)) { wire_close(w); return false; }
    return true;
}

// The address is a secret, so it is this session's password and comes from the keyring. Errors never repeat it.
static void hook_run(Session *s, Request *q, Result *r) {
    const char *url = s->password, *body = q->list[0].params ? q->list[0].values[0] : "";
    if (!*url) { result_fail(r, BQL_ERROR, "The address of the webhook is not in the keyring."); return; }
    bool tls = strncmp(url, "https://", 8) == 0;
    if (!tls && strncmp(url, "http://", 7) != 0) { result_fail(r, BQL_ERROR, "The address of a webhook starts with https://."); return; }
    const char *from = url + (tls ? 8 : 7), *path = from + strcspn(from, "/?#");
    char host[256] = "", port[8];
    size_t n = (size_t)(path - from);
    const char *colon = memchr(from, ':', n);
    size_t name = colon ? (size_t)(colon - from) : n;
    snprintf(port, sizeof port, "%s", tls ? "443" : "80");
    if (name < sizeof host) { memcpy(host, from, name); host[name] = 0; }
    if (colon) {
        size_t digits = n - name - 1;
        if (digits == 0 || digits > 5 || strspn(colon + 1, "0123456789") < digits) *host = 0;
        else { memcpy(port, colon + 1, digits); port[digits] = 0; }
    }
    for (const char *p = path; *p; p++) if ((unsigned char)*p <= ' ' || *p == 0x7f) *host = 0;
    if (!plain_host(host)) { result_fail(r, BQL_ERROR, "The address of the webhook could not be read."); return; }
    if (!tls && !here(host)) { result_fail(r, BQL_ERROR, "The address of a webhook starts with https://."); return; }
    Wire w;
    if (!reach(&w, s, host, port, tls, r)) return;
    Buf b = { 0 };
    char head[200];
    size_t end = strcspn(path, "#");
    say(&b, "POST ");
    if (*path != '/') say(&b, "/");
    push(&b, path, end);
    say(&b, " HTTP/1.1\r\nHost: ");
    say(&b, host);
    if (colon) { say(&b, ":"); say(&b, port); }
    snprintf(head, sizeof head, "\r\nUser-Agent: BloodQL\r\nContent-Type: application/json\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n", strlen(body));
    say(&b, head);
    say(&b, body);
    char line[1024];
    int code = 0;
    bool sent = wire_send(&w, b.data, b.len);
    free(b.data);
    // An answer such as "100 Continue" is not the last one.
    while (sent && line_of(&w, line, sizeof line)) {
        if (sscanf(line, "HTTP/%*d.%*d %d", &code) != 1) { code = 0; break; }
        if (code >= 200) break;
        while (line_of(&w, line, sizeof line) && *line) {}
        code = 0;
    }
    wire_close(&w);
    if (code >= 200 && code < 300) return;
    char why[200];
    if (!code) snprintf(why, sizeof why, "%s did not answer the webhook.", host);
    // A redirect could send the rows somewhere nobody chose.
    else if (code < 400) snprintf(why, sizeof why, "%s answered %d and points elsewhere. Use the new address.", host, code);
    else snprintf(why, sizeof why, "%s answered %d.", host, code);
    // What the server may do better in a moment is worth another try.
    result_fail(r, !code || code >= 500 || code == 429 ? BQL_LOST : BQL_ERROR, why);
}

const Engine hook_engine = { nothing_open, hook_run, nothing_close, nothing_cancel, .finishes = true, .loader = NULL };

static void base64(Buf *b, const char *data, size_t len) {
    static const char set[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const unsigned char *p = (const unsigned char *)data;
    for (size_t i = 0; i < len; i += 3) {
        uint32_t v = (uint32_t)p[i] << 16 | (i + 1 < len ? (uint32_t)p[i + 1] << 8 : 0) | (i + 2 < len ? p[i + 2] : 0);
        char four[4] = { set[v >> 18], set[v >> 12 & 63], i + 1 < len ? set[v >> 6 & 63] : '=', i + 2 < len ? set[v & 63] : '=' };
        push(b, four, 4);
    }
}

// Sends a command, or nothing, and reads the whole answer. False unless it begins with `want`.
static bool talk(Wire *w, const char *text, char want, char *answer, size_t room) {
    if (text && (!wire_send(w, text, strlen(text)) || !wire_send(w, "\r\n", 2))) { snprintf(answer, room, "The mail server hung up."); return false; }
    char line[2048];
    do {
        if (!line_of(w, line, sizeof line)) { snprintf(answer, room, "The mail server hung up."); return false; }
    } while (strlen(line) > 3 && line[3] == '-');
    snprintf(answer, room, "%.400s", line);
    return line[0] == want;
}

// Without line ends an address cannot smuggle in another command.
static bool plain_address(const char *a) {
    if (!*a || strlen(a) > 254) return false;
    for (const char *p = a; *p; p++) if ((unsigned char)*p <= ' ' || *p == 0x7f || *p == '<' || *p == '>') return false;
    return true;
}

// The target is a connection text with host, port and user. The values are from, to and the finished message.
static void mail_run(Session *s, Request *q, Result *r) {
    const Statement *st = &q->list[0];
    if (st->params != 3 || !plain_address(st->values[0]) || !plain_address(st->values[1])) { result_fail(r, BQL_ERROR, "The email needs an address to come from and one to go to."); return; }
    char *host = wire_setting(s->target, "host", ""), *port = wire_setting(s->target, "port", "465"), *user = wire_setting(s->target, "user", "");
    char answer[512] = "", line[700];
    Wire w;
    Buf b = { 0 };
    bool good = false;
    if (!plain_host(host) || !*port || strspn(port, "0123456789") != strlen(port)) { result_fail(r, BQL_ERROR, "The name or port of the mail server could not be read."); goto done; }
    bool at_once = strcmp(port, "465") == 0;
    if (!reach(&w, s, host, port, at_once, r)) goto done;
    good = talk(&w, NULL, '2', answer, sizeof answer) && talk(&w, "EHLO bloodql.local", '2', answer, sizeof answer);
    if (good && !at_once) {
        if (talk(&w, "STARTTLS", '2', answer, sizeof answer)) {
            // Anything the server said before the encryption began could be from someone else.
            w.from = w.to = 0;
            if (!wire_encrypt(&w, s, r)) { wire_close(&w); goto done; }
            good = talk(&w, "EHLO bloodql.local", '2', answer, sizeof answer);
        } else if (!here(host)) {
            snprintf(answer, sizeof answer, "The mail server does not encrypt, so nothing was sent.");
            good = false;
        }
    }
    if (good && *user) {
        say(&b, "AUTH PLAIN ");
        Buf pair = { 0 };
        push(&pair, "\0", 1);
        say(&pair, user);
        push(&pair, "\0", 1);
        say(&pair, s->password);
        base64(&b, pair.data, pair.len);
        memset(pair.data, 0, pair.len);
        free(pair.data);
        good = talk(&w, b.data, '2', answer, sizeof answer);
        memset(b.data, 0, b.len);
    }
    if (good) { snprintf(line, sizeof line, "MAIL FROM:<%s>", st->values[0]); good = talk(&w, line, '2', answer, sizeof answer); }
    if (good) { snprintf(line, sizeof line, "RCPT TO:<%s>", st->values[1]); good = talk(&w, line, '2', answer, sizeof answer); }
    if (good) good = talk(&w, "DATA", '3', answer, sizeof answer);
    if (good) {
        // A line that begins with a dot gets another one, since a dot alone ends the message.
        b.len = 0;
        bool begins = true;
        for (const char *p = st->values[2]; *p; p++) {
            if (begins && *p == '.') push(&b, ".", 1);
            push(&b, p, 1);
            begins = *p == '\n';
        }
        good = wire_send(&w, b.data, b.len) && talk(&w, "\r\n.", '2', answer, sizeof answer);
        if (good) talk(&w, "QUIT", '2', line, sizeof line);
    }
    wire_close(&w);
    // An answer that begins with 4 says to try again later.
    if (!good) result_fail(r, *answer == '4' || strstr(answer, "hung up") ? BQL_LOST : BQL_ERROR, *answer ? answer : "The mail server hung up.");
done:
    free(b.data);
    free(host);
    free(port);
    free(user);
}

const Engine mail_engine = { nothing_open, mail_run, nothing_close, nothing_cancel, .finishes = true, .loader = NULL };
