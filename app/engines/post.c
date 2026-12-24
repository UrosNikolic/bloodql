// Sends the result of a schedule to a webhook or by email. Both only go to servers whose certificate
// is good, except on this computer itself, which is how the tests do it.
#include "engine.h"
#include "web.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool nothing_open(Session *s, Result *r) {
    (void)r;
    s->conn = s;
    return true;
}
static void nothing_close(Session *s) { s->conn = NULL; }
static void nothing_cancel(Session *s) { (void)s; }

// The address is a secret, so it is this session's password and comes from the keyring. Errors never repeat it.
static void hook_run(Session *s, Request *q, Result *r) {
    const char *url = s->password, *body = q->list[0].params ? q->list[0].values[0] : "";
    if (!*url) { result_fail(r, BQL_ERROR, "The address of the webhook is not in the keyring."); return; }
    Address a;
    bool web = strncmp(url, "https://", 8) == 0 || strncmp(url, "http://", 7) == 0;
    if (web && !web_address(url, &a)) { result_fail(r, BQL_ERROR, "The address of the webhook could not be read."); return; }
    if (!web || (!a.tls && !web_here(a.host))) { result_fail(r, BQL_ERROR, "The address of a webhook starts with https://."); return; }
    Web w = { 0 };
    if (!web_reach(&w.wire, s, a.host, a.port, a.tls, r)) return;
    int code = web_ask(&w, &a, "", body) ? w.code : 0;
    wire_close(&w.wire);
    const char *host = a.host;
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
        web_push(b, four, 4);
    }
}

// Sends a command, or nothing, and reads the whole answer. False unless it begins with `want`.
static bool talk(Wire *w, const char *text, char want, char *answer, size_t room) {
    if (text && (!wire_send(w, text, strlen(text)) || !wire_send(w, "\r\n", 2))) { snprintf(answer, room, "The mail server hung up."); return false; }
    char line[2048];
    do {
        if (!web_line(w, line, sizeof line)) { snprintf(answer, room, "The mail server hung up."); return false; }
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
    if (!web_plain(host) || !*port || strspn(port, "0123456789") != strlen(port)) { result_fail(r, BQL_ERROR, "The name or port of the mail server could not be read."); goto done; }
    bool at_once = strcmp(port, "465") == 0;
    if (!web_reach(&w, s, host, port, at_once, r)) goto done;
    good = talk(&w, NULL, '2', answer, sizeof answer) && talk(&w, "EHLO bloodql.local", '2', answer, sizeof answer);
    if (good && !at_once) {
        if (talk(&w, "STARTTLS", '2', answer, sizeof answer)) {
            // Anything the server said before the encryption began could be from someone else.
            w.from = w.to = 0;
            if (!wire_encrypt(&w, s, r)) { wire_close(&w); goto done; }
            good = talk(&w, "EHLO bloodql.local", '2', answer, sizeof answer);
        } else if (!web_here(host)) {
            snprintf(answer, sizeof answer, "The mail server does not encrypt, so nothing was sent.");
            good = false;
        }
    }
    if (good && *user) {
        web_say(&b, "AUTH PLAIN ");
        Buf pair = { 0 };
        web_push(&pair, "\0", 1);
        web_say(&pair, user);
        web_push(&pair, "\0", 1);
        web_say(&pair, s->password);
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
            if (begins && *p == '.') web_push(&b, ".", 1);
            web_push(&b, p, 1);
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
