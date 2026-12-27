// Talks to a language model over HTTPS. What it says arrives piece by piece, one row for every event of the server.
// It knows nothing about what is asked. `asking.blood` writes the questions and reads the answers.
#include "web.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// A server on this computer may load its model first, and one far away may think.
enum { PATIENCE = 600, MOST_ANSWER = 16 << 20, MOST_WRONG = 64 << 10 };

typedef struct { Web *web; } Mind;

static bool mind_open(Session *s, Result *r) {
    (void)r;
    s->conn = calloc(1, sizeof(Mind));
    if (!s->conn) abort();
    return true;
}
static void mind_close(Session *s) {
    free(s->conn);
    s->conn = NULL;
}

// The connection in use, for the thread that may want to end it.
static void show(Session *s, Web *web) {
    pthread_mutex_lock(&s->lock);
    ((Mind *)s->conn)->web = web;
    pthread_mutex_unlock(&s->lock);
}
static void mind_cancel(Session *s) {
    pthread_mutex_lock(&s->lock);
    Mind *m = s->conn;
    if (m && m->web) wire_stop(&m->web->wire);
    pthread_mutex_unlock(&s->lock);
}

static bool stopped(Session *s) {
    pthread_mutex_lock(&s->lock);
    bool yes = s->cancelled || s->closing;
    pthread_mutex_unlock(&s->lock);
    return yes;
}

static void one_column(Result *r) {
    result_columns(r, 1);
    r->names[0] = copy_text("said");
    r->types[0] = copy_text("text");
}

// Reads the events. Each is the text after `data:`, and an empty line ends it.
static bool events(Session *s, Request *q, Web *web, Result *r) {
    char some[4096];
    Buf line = { 0 }, said = { 0 };
    size_t n;
    bool ok = true;
    while (ok && (n = web_some(web, some, sizeof some)) > 0) {
        for (size_t i = 0; i < n && ok; i++) {
            if (some[i] != '\n') { web_push(&line, some + i, 1); ok = line.len < MOST_ANSWER; continue; }
            if (line.len && line.data[line.len - 1] == '\r') line.data[--line.len] = 0;
            if (line.len == 0) {
                if (said.len) {
                    if (!r->columns) one_column(r);
                    result_value(r, said.data, said.len, false);
                }
                said.len = 0;
            } else if (strncmp(line.data, "data:", 5) == 0) {
                const char *from = line.data + 5;
                if (*from == ' ') from++;
                if (said.len) web_push(&said, "\n", 1);
                web_say(&said, from);
                ok = said.len < MOST_ANSWER;
            }
            line.len = 0;
        }
        // Nothing more is here yet, so the window gets what there is.
        if (r->rows && web_idle(web)) result_piece(s, q, r, 0);
    }
    if (said.len) {
        if (!r->columns) one_column(r);
        result_value(r, said.data, said.len, false);
    }
    free(line.data);
    free(said.data);
    return ok;
}

// The statement is the address. Its values are how the key is sent, further headers, and the body when there is one.
static void mind_run(Session *s, Request *q, Result *r) {
    const Statement *st = &q->list[0];
    Address a;
    if (st->params != 3 || !st->values[0] || !st->values[1] || !web_address(st->sql, &a)) { result_fail(r, BQL_ERROR, "The address could not be read."); return; }
    // Anyone on the way could read the key and the names.
    if (!a.tls && !web_near(a.host)) { result_fail(r, BQL_ERROR, "The address has to start with https://, except on your own network."); return; }
    for (const char *p = s->password; *p; p++) if ((unsigned char)*p <= ' ' || *p == 0x7f) { result_fail(r, BQL_ERROR, "The key has a space or a line end in it."); return; }
    Web web = { 0 };
    if (!web_reach(&web.wire, s, a.host, a.port, a.tls, r)) return;
    show(s, &web);
    wire_patience(&web.wire, PATIENCE);
    Buf more = { 0 };
    if (*s->password) {
        const char *auth = strcmp(st->values[0], "x-api-key") == 0 ? "x-api-key: "
            : strcmp(st->values[0], "x-goog-api-key") == 0 ? "x-goog-api-key: "
            : "Authorization: Bearer ";
        web_say(&more, auth);
        web_say(&more, s->password);
        web_say(&more, "\r\n");
    }
    web_say(&more, st->values[1]);
    bool answered = !stopped(s) && web_ask(&web, &a, more.data ? more.data : "", st->values[2]);
    if (more.data) memset(more.data, 0, more.len);
    free(more.data);
    char some[4096], why[320];
    if (!answered) {
        snprintf(why, sizeof why, "%s did not answer.", a.host);
        result_fail(r, BQL_LOST, why);
    } else if (web.code >= 200 && web.code < 300 && web.events) {
        if (!events(s, q, &web, r)) result_fail(r, BQL_ERROR, "The answer is too long.");
    } else {
        bool good = web.code >= 200 && web.code < 300;
        Buf all = { 0 };
        size_t n, most = good ? MOST_ANSWER : MOST_WRONG;
        while (all.len < most && (n = web_some(&web, some, sizeof some)) > 0) web_push(&all, some, n);
        if (good) {
            one_column(r);
            result_value(r, all.data ? all.data : "", all.len, false);
        } else {
            // What the server said goes along as it is. The window finds the sentence in it.
            result_fail(r, web.code >= 500 || web.code == 429 ? BQL_LOST : BQL_ERROR, all.data ? all.data : "");
            snprintf(why, sizeof why, "%d", web.code);
            free(r->code);
            r->code = copy_text(why);
            if (web.wait) {
                snprintf(why, sizeof why, "%u", web.wait);
                free(r->hint);
                r->hint = copy_text(why);
            }
        }
        free(all.data);
    }
    show(s, NULL);
    wire_close(&web.wire);
}

const Engine mind_engine = { mind_open, mind_run, mind_close, mind_cancel, .loader = NULL };
