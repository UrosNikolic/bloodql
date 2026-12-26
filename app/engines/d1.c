// D1 speaks SQLite, but a transaction lasts for one HTTP request.
#include "begin.h"
#include "load.h"
#include "papers.h"
#include "reading.h"
#include "web.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <openssl/crypto.h>
#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

enum { D1_PARAMS = 100, D1_SQL = 100000, D1_MAX_REPLY = 64u << 20 };
static const long long D1_SAFE_INT = 9007199254740991LL;

typedef struct {
    Web web;
    Address address;
    bool forcing;
} D1;

static bool d1_fail(Result *r, uint32_t status, const char *code, const char *why) {
    result_fail(r, status, why);
    free(r->code);
    r->code = copy_text(code);
    return false;
}

static bool d1_invalid(Result *r) {
    return d1_fail(r, BQL_LOST, "", "Cloudflare D1 sent an incomplete answer. Check the connection and try again.");
}

static bool d1_conflict(Result *r) {
    return d1_fail(r, BQL_ERROR, "conflict", "The number of rows changed was different, so nothing was changed. Refresh the table and try again.");
}

static bool d1_stopped(Session *s) {
    pthread_mutex_lock(&s->lock);
    bool stopped = s->cancelled;
    pthread_mutex_unlock(&s->lock);
    return stopped;
}

// SQLite ends a comment at the first closing mark. It does not nest comments or treat # as a comment.
static const char *d1_space(const char *p) {
    for (;;) {
        if (isspace((unsigned char)*p)) p++;
        else if (*p == '-' && p[1] == '-') p += strcspn(p, "\n");
        else if (*p == '/' && p[1] == '*') {
            const char *end = strstr(p + 2, "*/");
            if (!end) return p + strlen(p);
            p = end + 2;
        } else return p;
    }
}

static const char *d1_word(const char *p) {
    while (inner(*p)) p++;
    return p;
}

static bool d1_pragma(const char *p) {
    static const char *const tables[] = { "table_list", "table_info", "table_xinfo", "foreign_key_list",
        "foreign_key_check", "index_list", "index_info", "index_xinfo", "quick_check", NULL };
    static const char *const settings[] = { "data_version", "page_size", "encoding", "foreign_keys",
        "defer_foreign_keys", "legacy_alter_table", "case_sensitive_like", "ignore_check_constraints",
        "recursive_triggers", "reverse_unordered_selects", NULL };
    const char *end = d1_word(p);
    if (*d1_space(end) == '.') { p = d1_space(d1_space(end) + 1); end = d1_word(p); }
    const char *next = d1_space(end);
    if (named(p, end - p, tables)) return true;
    return (!*next || *next == ';') && named(p, end - p, settings);
}

// Check the complete text, including the statement after a WITH. Keep quoted text and comments byte for byte.
static bool d1_sql(const Statement *st, bool read, Buf *out, bool *numbers, Result *r) {
    static const char *const reads[] = { "select", "values", NULL };
    static const char *const writes[] = { "insert", "update", "delete", "replace", NULL };
    const char *from = st->sql, *p = d1_space(from), *lead = p;
    while (*lead == '(') lead = d1_space(lead + 1);
    const char *end = d1_word(lead);
    size_t n = end - lead;
    bool with = n == 4 && !strncasecmp(lead, "with", n);
    bool pragma = n == 6 && !strncasecmp(lead, "pragma", n);
    bool is_create = n == 6 && !strncasecmp(lead, "create", n);
    bool allowed = named(lead, n, reads) || (n == 7 && !strncasecmp(lead, "explain", n)) || (pragma && d1_pragma(d1_space(end)));
    if (read && !with && !allowed) goto refused;
    bool trigger = false;
    int depth = 0, words = 0, blocks = 0;
    while (*p) {
        if (*p == '\'' || *p == '"' || *p == 96) p = over_quote(p, false);
        else if (*p == '[') { p += strcspn(p, "]"); if (*p) p++; }
        else if (*p == '@' && !strncmp(p, "@num", 4) && isdigit((unsigned char)p[4])) {
            char *after;
            unsigned long i = strtoul(p + 4, &after, 10);
            if (!i || i > D1_PARAMS || i > st->params || inner(*after) || *after == '(' || *after == ':') goto limits;
            numbers[i - 1] = true;
            web_push(out, from, p - from);
            web_say(out, "?");
            from = p + 4;
            p = after;
        } else if (letter(*p)) {
            end = d1_word(p);
            size_t wlen = (size_t)(end - p);
            words++;
            if (is_create && !depth && words <= 5 && wlen == 7 && !strncasecmp(p, "trigger", 7)) trigger = true;
            if (trigger) {
                if (wlen == 5 && !strncasecmp(p, "begin", 5)) blocks++;
                else if (blocks && wlen == 4 && !strncasecmp(p, "case", 4)) blocks++;
                else if (blocks && wlen == 3 && !strncasecmp(p, "end", 3)) blocks--;
            }
            if (read && with && !depth) {
                if (named(p, wlen, writes)) goto refused;
                if (named(p, wlen, reads)) { allowed = true; with = false; }
            }
            p = end;
        } else {
            if (*p == ';' && !blocks && *d1_space(p + 1)) return d1_fail(r, BQL_ERROR, "", "Only one statement can run here.");
            if (read && pragma && *p == '=') goto refused;
            // Only positional parameters are supported. SQLite's named parameters may contain parentheses.
            if (read && strchr("$@:", *p)) return d1_fail(r, BQL_ERROR, "", "Only positional parameters are supported in Cloudflare D1.");
            if (*p == '(') depth++;
            if (*p == ')') depth--;
            p++;
        }
        p = d1_space(p);
    }
    if (read && !allowed) goto refused;
    web_push(out, from, p - from);
    if (out->len <= D1_SQL && st->params <= D1_PARAMS) return true;
limits:
    return d1_fail(r, BQL_ERROR, "", "Shorten the statement to 100,000 bytes and at most 100 parameters for Cloudflare D1.");
refused:
    return d1_fail(r, BQL_ERROR, "reading", "Only reading is allowed here.");
}

// Emit a finite JSON number only when V8 JSON.parse keeps its exact value. Larger 64-bit integers go as text.
static bool d1_emit_number(Buf *body, const char *p, size_t n, bool strict, Result *r) {
    while (n && isspace((unsigned char)*p)) { p++; n--; }
    while (n && isspace((unsigned char)p[n - 1])) n--;
    if (!n || n >= 128) {
        if (strict) return d1_fail(r, BQL_ERROR, "", "Enter a number for this parameter.");
        json_text(body, p, n);
        return true;
    }
    char buf[128];
    memcpy(buf, p, n);
    buf[n] = 0;
    bool has_dot = memchr(buf, '.', n) != NULL;
    bool has_exp = memchr(buf, 'e', n) != NULL || memchr(buf, 'E', n) != NULL;
    if (!has_dot && !has_exp) {
        char *end = NULL;
        errno = 0;
        long long whole = strtoll(buf, &end, 10);
        if (end && !*end && end != buf) {
            if (!errno && whole >= -D1_SAFE_INT && whole <= D1_SAFE_INT) {
                char out[32];
                snprintf(out, sizeof out, "%lld", whole);
                web_say(body, out);
                return true;
            }
            json_text(body, buf, n);
            return true;
        }
    }
    char *end = NULL;
    errno = 0;
    double real = strtod(buf, &end);
    if (!end || *end || end == buf || !isfinite(real)) {
        if (strict) return d1_fail(r, BQL_ERROR, "", "Enter a number for this parameter.");
        json_text(body, p, n);
        return true;
    }
    const char *norm = buf[0] == '+' ? buf + 1 : buf;
    size_t norm_len = strlen(norm);
    if ((*norm == '-' || isdigit((unsigned char)*norm)) && is_json(norm, norm_len)) {
        web_push(body, norm, norm_len);
        return true;
    }
    char out[48];
    snprintf(out, sizeof out, "%.17g", real);
    if (is_json(out, strlen(out))) web_say(body, out);
    else json_text(body, p, n);
    return true;
}

static bool d1_statement(Buf *body, const Statement *st, bool read, Result *r) {
    Buf sql = { 0 };
    bool numbers[D1_PARAMS] = { 0 };
    bool ok = d1_sql(st, read, &sql, numbers, r);
    if (ok) {
        web_say(body, "{\"sql\":");
        json_text(body, sql.data, sql.len);
        web_say(body, ",\"params\":[");
        for (uint32_t i = 0; i < st->params; i++) {
            const char *v = st->values[i];
            if (i) web_say(body, ",");
            if (!v) web_say(body, "null");
            else if (!numbers[i]) json_text(body, v, strlen(v));
            else if (!d1_emit_number(body, v, strlen(v), true, r)) { ok = false; break; }
        }
        web_say(body, "]}");
    }
    free(sql.data);
    return ok;
}

// Slices of a validated reply. Rows are visited in order so exports need no second copy of the result.
typedef struct { const char *p, *end; } D1Json;

static char d1_kind(D1Json v) { return v.p && v.p < v.end ? *v.p : 0; }

static void d1_skip(D1Json *v) {
    while (v->p < v->end && isspace((unsigned char)*v->p)) v->p++;
}

static D1Json d1_items(D1Json v) {
    if (d1_kind(v) != '[' && d1_kind(v) != '{') return (D1Json){ 0 };
    return (D1Json){ v.p + 1, v.end - 1 };
}

static D1Json d1_next(D1Json *v) {
    if (!v->p) return (D1Json){ 0 };
    d1_skip(v);
    if (v->p < v->end && (*v->p == ',' || *v->p == ':')) { v->p++; d1_skip(v); }
    if (v->p >= v->end) return (D1Json){ 0 };
    const char *from = v->p;
    const char *end = json_over(from, v->end, 0);
    if (!end) { v->p = v->end; return (D1Json){ 0 }; }
    v->p = end;
    return (D1Json){ from, end };
}

static D1Json d1_root(const Buf *b) {
    D1Json whole = { b->data, b->data + b->len };
    return d1_next(&whole);
}

static D1Json d1_field(D1Json v, const char *name) {
    if (d1_kind(v) == '{') {
        D1Json rest = d1_items(v), key;
        size_t n = strlen(name);
        while ((key = d1_next(&rest)).p) {
            D1Json value = d1_next(&rest);
            if ((size_t)(key.end - key.p) == n + 2 && !memcmp(key.p + 1, name, n)) return value;
        }
    }
    return (D1Json){ 0 };
}

static char *d1_text(D1Json v) {
    if (d1_kind(v) != '"') return NULL;
    Buf out = { 0 };
    json_plain(&out, v.p + 1, v.end - v.p - 2);
    web_say(&out, "");
    return out.data;
}

static bool d1_has_errors(const Buf *reply) {
    if (!reply->len || !is_json(reply->data, reply->len)) return false;
    D1Json root = d1_root(reply);
    if (d1_kind(root) != '{') return false;
    D1Json errors = d1_items(d1_field(root, "errors"));
    return d1_next(&errors).p != NULL || d1_kind(d1_field(root, "error")) == '"';
}

static bool d1_error(Session *s, D1Json v, bool guarded, Result *r) {
    D1Json errors = d1_items(d1_field(v, "errors"));
    char *why = d1_text(d1_field(d1_next(&errors), "message"));
    if (!why) why = d1_text(d1_field(v, "error"));
    if (!why) why = d1_text(d1_field(v, "message"));
    size_t plen = strlen(s->password);
    bool leaks = why && plen >= 4 && strstr(why, s->password) != NULL;
    if (why && !leaks) {
        const char *tag = guarded ? strstr(why, "bql_conflict_") : NULL;
        if (tag) {
            r->failed_at = (uint32_t)strtoul(tag + 13, NULL, 10);
            d1_conflict(r);
        } else if (strstr(why, "bql_rebuild_rows")) {
            d1_fail(r, BQL_ERROR, "", "Not every row could be moved, so nothing was changed.");
        } else if (strstr(why, "bql_rebuild_fk")) {
            d1_fail(r, BQL_ERROR, "", "Rows in other tables would no longer point at anything, so nothing was changed.");
        } else {
            result_fail(r, BQL_ERROR, why);
        }
    } else {
        result_fail(r, BQL_ERROR, "Cloudflare D1 refused the statement. Check the SQL and your token permissions.");
    }
    free(why);
    return false;
}

static bool d1_rows(D1Json item, Result *r, uint64_t limit) {
    D1Json data = d1_field(item, "results"), names = d1_items(d1_field(data, "columns"));
    D1Json rows = d1_items(d1_field(data, "rows")), rest = names, row, value;
    uint32_t width = 0;
    while (d1_next(&rest).p) width++;
    result_columns(r, width);
    for (uint32_t i = 0; i < width; i++) {
        r->names[i] = d1_text(d1_next(&names));
        if (!r->names[i]) return d1_invalid(r);
        r->types[i] = copy_text("");
    }
    // 1 = integer, 2 = real, 4 = text, 8 = blob.
    uint8_t *holds = calloc(width + 1, 1);
    if (!holds) abort();
    Buf plain = { 0 };
    while ((row = d1_next(&rows)).p) {
        if ((limit && r->rows >= limit) || r->truncated) { r->truncated = true; break; }
        if (!width || d1_kind(row) != '[') goto bad;
        D1Json cells = d1_items(row);
        for (uint32_t i = 0; i < width; i++) {
            value = d1_next(&cells);
            if (!value.p) goto bad;
            char kind = d1_kind(value);
            const char *p = value.p;
            size_t n = value.end - value.p;
            plain.len = 0;
            r->raw = false;
            if (kind == '"') {
                json_plain(&plain, p + 1, n - 2);
                p = plain.data ? plain.data : ""; n = plain.len;
                holds[i] |= 4;
            } else if (kind == '[') {
                D1Json bytes = d1_items(value), byte;
                web_say(&plain, "x'");
                while ((byte = d1_next(&bytes)).p) {
                    char *end, hex[2];
                    unsigned long x = strtoul(byte.p, &end, 10);
                    if (x > 255 || end != byte.end || *byte.p == '-') goto bad;
                    uint8_t b = (uint8_t)x;
                    hex_of(hex, &b, 1);
                    web_push(&plain, hex, 2);
                }
                web_say(&plain, "'");
                p = plain.data; n = plain.len;
                r->raw = true;
                holds[i] |= 8;
                if (r->flow && !r->rows) { free(r->types[i]); r->types[i] = copy_text("blob"); }
            } else if (kind == '{') goto bad;
            else if (kind != 'n') {
                if (kind == 't' || kind == 'f') { p = kind == 't' ? "1" : "0"; n = 1; }
                holds[i] |= memchr(p, '.', n) || memchr(p, 'e', n) || memchr(p, 'E', n) ? 2 : 1;
                r->raw = r->flow != NULL;
                if (r->flow && !r->rows) { free(r->types[i]); r->types[i] = copy_text(holds[i] == 1 ? "integer" : "real"); }
            }
            result_value(r, p, n, kind == 'n');
        }
        if (d1_next(&cells).p) goto bad;
    }
    for (uint32_t i = 0; i < width; i++) if (!r->flow && holds[i]) {
        if (holds[i] == 8) { free(r->types[i]); r->types[i] = copy_text("blob"); }
        else if (holds[i] < 4) { free(r->types[i]); r->types[i] = copy_text(holds[i] == 1 ? "integer" : "real"); }
    }
    free(plain.data);
    free(holds);
    return r->status == BQL_OK;
bad:
    free(plain.data);
    free(holds);
    return d1_invalid(r);
}

static void d1_disconnect(Session *s, D1 *c) {
    pthread_mutex_lock(&s->lock);
    wire_close(&c->web.wire);
    pthread_mutex_unlock(&s->lock);
}

static bool d1_post(Session *s, Buf *body, bool read, bool force, Buf *reply, Result *r) {
    D1 *c = s->conn;
    Web *web = &c->web;
    Wire *w = &web->wire;
    bool ok = false;
    if (force) {
        pthread_mutex_lock(&s->lock);
        c->forcing = true;
        pthread_mutex_unlock(&s->lock);
    }
    if (w->fd >= 0 && wire_gone(w)) d1_disconnect(s, c);
    bool retry = (read || force) && w->fd >= 0;
    for (;;) {
        if (!force && d1_stopped(s)) { d1_fail(r, BQL_CANCELLED, "", "Stopped."); goto finish; }
        if (w->fd < 0) {
            Wire fresh = { .fd = -1 };
            bool was_cancelled = false;
            if (force) {
                pthread_mutex_lock(&s->lock);
                was_cancelled = s->cancelled;
                if (!s->closing) s->cancelled = false;
                pthread_mutex_unlock(&s->lock);
            }
            bool opened = wire_open(&fresh, s, c->address.port, r);
            if (force) {
                pthread_mutex_lock(&s->lock);
                if (was_cancelled) s->cancelled = true;
                pthread_mutex_unlock(&s->lock);
            }
            if (!opened) goto finish;
            pthread_mutex_lock(&s->lock);
            *w = fresh;
            bool stopped = !force && s->cancelled;
            pthread_mutex_unlock(&s->lock);
            if (stopped) { d1_disconnect(s, c); d1_fail(r, BQL_CANCELLED, "", "Stopped."); goto finish; }
            if (c->address.tls && !wire_encrypt(w, s, r)) { d1_disconnect(s, c); goto finish; }
            if (force) wire_patience(w, 10); else wire_be_patient(w);
            if (!force && d1_stopped(s)) { d1_disconnect(s, c); d1_fail(r, BQL_CANCELLED, "", "Stopped."); goto finish; }
        } else if (force) {
            wire_patience(w, 10);
        }
        web->keep = !force;
        web->broken = false;
        size_t room = strlen(s->password) + 40;
        char *auth = malloc(room);
        if (!auth) abort();
        snprintf(auth, room, "Authorization: Bearer %s\r\n", s->password);
        if (!read) s->stage = 2;
        bool sent = web_ask(web, &c->address, auth, body->data);
        OPENSSL_cleanse(auth, room);
        free(auth);
        if (sent) break;
        d1_disconnect(s, c);
        if (!force && d1_stopped(s)) { d1_fail(r, BQL_CANCELLED, "", "Stopped."); goto finish; }
        if (!retry) { d1_fail(r, BQL_LOST, "", "Cloudflare D1 closed the connection. Check the database before trying again."); goto finish; }
        retry = false;
    }
    int code = web->code;
    if (code >= 300 && code < 400) {
        d1_disconnect(s, c);
        d1_fail(r, BQL_ERROR, "", "Cloudflare D1 sent a redirect. Check the host.");
        goto finish;
    }
    char piece[16384];
    size_t n;
    while ((n = web_some(web, piece, sizeof piece))) {
        if (reply->len + n > D1_MAX_REPLY) {
            d1_disconnect(s, c);
            d1_fail(r, BQL_ERROR, "", "Cloudflare D1 sent an answer larger than 64 MB. Add a LIMIT to narrow the result.");
            goto finish;
        }
        web_push(reply, piece, n);
    }
    if (!web->keep || web->broken || code >= 400) d1_disconnect(s, c);
    if (!force && d1_stopped(s)) { d1_fail(r, BQL_CANCELLED, "", "Stopped."); goto finish; }
    if (code == 401 || code == 403) { d1_fail(r, BQL_LOST, "28P01", "Cloudflare D1 refused the API token. Check its permissions."); goto finish; }
    if (code == 404) { d1_fail(r, BQL_ERROR, "", "Cloudflare D1 cannot find this database. Check the account ID and database ID."); goto finish; }
    if (code == 413) { d1_fail(r, BQL_ERROR, "", "The request is too large for Cloudflare D1. Split it into smaller batches."); goto finish; }
    if (code == 429) { d1_fail(r, BQL_LOST, "", "Cloudflare D1 is busy. Try again later."); goto finish; }
    if (code >= 500) {
        if (!web->broken && d1_has_errors(reply)) { ok = true; goto finish; }
        d1_fail(r, BQL_LOST, "", "Cloudflare D1 is busy. Try again later.");
        goto finish;
    }
    if (web->broken || !reply->len || !is_json(reply->data, reply->len)) {
        if (code >= 400) {
            char why[120];
            snprintf(why, sizeof why, "Cloudflare D1 answered HTTP %d. Check the host and connection settings.", code);
            d1_fail(r, BQL_ERROR, "", why);
        } else {
            d1_invalid(r);
        }
        goto finish;
    }
    ok = true;
finish:
    if (force) {
        pthread_mutex_lock(&s->lock);
        c->forcing = false;
        pthread_mutex_unlock(&s->lock);
    }
    return ok;
}

// A guard is part of the same batch as the edit. Merely inspecting meta.changes after commit would be too late.
typedef struct {
    Buf body;
    uint32_t count;
    bool batch, guarded;
} D1Batch;

static void d1_begin_item(D1Batch *b) {
    if (b->count++) web_say(&b->body, ",");
    else if (b->batch) web_say(&b->body, "{\"batch\":[");
}

static bool d1_add(D1Batch *b, const Statement *st, uint32_t index, bool read, Result *r) {
    d1_begin_item(b);
    if (!d1_statement(&b->body, st, read, r)) return false;
    if (st->expected >= 0 && !read) {
        char check[140];
        snprintf(check, sizeof check, "SELECT CASE WHEN changes() <> %lld THEN json_extract('{}', 'bql_conflict_%u') END", (long long)st->expected, index);
        b->guarded = true;
        d1_begin_item(b);
        return d1_statement(&b->body, &(Statement){ .sql = check }, true, r);
    }
    return true;
}

static bool d1_add_sql(D1Batch *b, const char *sql, Result *r) {
    return d1_add(b, &(Statement){ .sql = sql, .expected = -1 }, 0, false, r);
}

static uint64_t d1_changes(D1Json item) {
    D1Json changes = d1_field(d1_field(item, "meta"), "changes");
    return changes.p ? strtoull(changes.p, NULL, 10) : 0;
}

// With no request, the caller wants just the number of changes, never the rows of a script.
static bool d1_answers(Session *s, D1Batch *b, Request *q, uint32_t from, uint32_t expect, Buf *reply, Result *r) {
    D1Json all = d1_root(reply);
    if (((D1 *)s->conn)->web.code >= 400 || d1_kind(d1_field(all, "success")) != 't') return d1_error(s, all, b->guarded, r);
    D1Json items = d1_items(d1_field(all, "result")), item;
    bool read = q && (q->flags & BQL_READ_ONLY);
    uint64_t changed = 0;
    uint32_t original = 0;
    while ((item = d1_next(&items)).p) {
        if (q) r->failed_at = from + original;
        if (d1_kind(d1_field(item, "success")) != 't') return d1_error(s, item, b->guarded, r);
        uint64_t changes = d1_changes(item);
        changed += changes;
        const Statement *st = q && original < expect ? &q->list[from + original] : NULL;
        if (st && st->expected >= 0 && !read) {
            if (changes != (uint64_t)st->expected) return d1_conflict(r);
            D1Json guard = d1_next(&items);
            if (!guard.p || d1_kind(d1_field(guard, "success")) != 't') return d1_conflict(r);
        }
        if (q && st) {
            if (!d1_rows(item, r, q->max_rows)) return false;
            r->affected = read ? r->rows : changes;
            result_step(s, q, r, from + original);
        }
        original++;
    }
    if (q && original != expect) return d1_invalid(r);
    if (!q) r->affected = changed;
    return true;
}

static bool d1_send(Session *s, D1Batch *b, Request *q, uint32_t from, uint32_t expect, bool force, Result *r) {
    if (b->batch) web_say(&b->body, "]}");
    Buf reply = { 0 };
    bool ok = d1_post(s, &b->body, q && (q->flags & BQL_READ_ONLY), force, &reply, r) && d1_answers(s, b, q, from, expect, &reply, r);
    free(reply.data);
    return ok;
}

static void d1_close(Session *s) {
    pthread_mutex_lock(&s->lock);
    D1 *c = s->conn;
    s->conn = NULL;
    pthread_mutex_unlock(&s->lock);
    if (c) {
        wire_close(&c->web.wire);
        sqlite3_free((void *)c->address.path);
        free(c);
    }
}

static void d1_cancel(Session *s) {
    D1 *c = s->conn;
    if (c && !c->forcing) wire_stop(&c->web.wire);
}

static void d1_cut(Session *s) {
    D1 *c = s->conn;
    if (!c) return;
    wire_stop(&c->web.wire);
    tunnel_dead(c->web.wire.tunnel);
}

static bool d1_id(const char *id) {
    return *id && !id[strspn(id, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")];
}

static bool d1_query(Session *s, const Statement *st, Result *r) {
    Request q = { .flags = BQL_READ_ONLY, .statements = 1, .list = (Statement *)st };
    D1Batch b = { 0 };
    bool ok = d1_add(&b, st, 0, true, r) && d1_send(s, &b, &q, 0, 1, false, r);
    free(b.body.data);
    return ok;
}

static bool d1_open(Session *s, Result *r) {
    if (!*s->password) return d1_fail(r, BQL_LOST, "password", "Cloudflare D1 wants an API token. Enter one in the connection settings.");
    for (const unsigned char *p = (const unsigned char *)s->password; *p; p++)
        if (*p <= ' ' || *p >= 127) return d1_fail(r, BQL_LOST, "28P01", "Check the API token for spaces or line breaks.");
    D1 *c = calloc(1, sizeof *c);
    if (!c) abort();
    c->web.wire.fd = -1;
    Address *a = &c->address;
    a->tls = wire_wants_tls(s->target);
    char *account = wire_setting(s->target, "user", ""), *database = wire_setting(s->target, "dbname", "");
    char *host = wire_setting(s->target, "host", "api.cloudflare.com"), *port = wire_setting(s->target, "port", a->tls ? "443" : "80");
    bool ok = d1_id(account) && d1_id(database) && web_plain(host) && strlen(port) <= 5 && !port[strspn(port, "0123456789")] && atoi(port) > 0 && atoi(port) <= 65535;
    if (ok) {
        snprintf(a->host, sizeof a->host, "%s", host);
        snprintf(a->port, sizeof a->port, "%s", port);
        a->own_port = strcmp(port, a->tls ? "443" : "80") != 0;
        a->path = sqlite3_mprintf("/client/v4/accounts/%s/d1/database/%s/raw", account, database);
        if (!a->path) abort();
        a->path_len = strlen(a->path);
    }
    free(host); free(port); free(account); free(database);
    if (!ok) { free(c); return d1_fail(r, BQL_ERROR, "", "Check the Cloudflare D1 host, port, account ID and database ID."); }
    pthread_mutex_lock(&s->lock);
    s->conn = c;
    pthread_mutex_unlock(&s->lock);
    Result *probe = result_new();
    ok = d1_query(s, &(Statement){ .sql = "SELECT 1", .expected = -1 }, probe);
    if (!ok) { d1_fail(r, probe->status, probe->code, probe->error); d1_close(s); }
    result_drop(probe);
    return ok;
}

static bool d1_has_writable_column(sqlite3 *db, const char *made, const char *name) {
    sqlite3_stmt *stmt = NULL;
    char *ask = sqlite3_mprintf("SELECT 1 FROM pragma_table_xinfo(%Q) WHERE hidden = 0 AND name = %Q", made, name);
    bool found = ask && sqlite3_prepare_v2(db, ask, -1, &stmt, NULL) == SQLITE_OK && sqlite3_step(stmt) == SQLITE_ROW;
    sqlite3_finalize(stmt);
    sqlite3_free(ask);
    return found;
}

static int64_t d1_ask_number(Session *s, const char *sql, const char *param, Result *r, bool *ok) {
    Statement st = { .sql = sql, .params = param ? 1 : 0, .values = param ? &param : NULL, .expected = -1 };
    Result *got = result_new();
    uint64_t n = 0;
    *ok = d1_query(s, &st, got);
    if (*ok && got->rows) result_number(got, &n);
    else if (!*ok) d1_fail(r, got->status, got->code, got->error);
    result_drop(got);
    return (int64_t)n;
}

static bool d1_dropped_earlier(const Request *q, uint32_t at, const char *type, const char *name) {
    size_t tlen = strlen(type);
    for (uint32_t k = 0; k < at; k++) {
        const char *p = d1_space(q->list[k].sql), *end = d1_word(p);
        if ((size_t)(end - p) != 4 || strncasecmp(p, "drop", 4)) continue;
        p = d1_space(end);
        end = d1_word(p);
        if ((size_t)(end - p) != tlen || strncasecmp(p, type, tlen)) continue;
        p = d1_space(end);
        end = d1_word(p);
        if ((size_t)(end - p) == 2 && !strncasecmp(p, "if", 2)) {
            p = d1_space(end);
            end = d1_word(p);
            if ((size_t)(end - p) != 6 || strncasecmp(p, "exists", 6)) continue;
            p = d1_space(end);
        }
        // Skip optional `main.` schema qualifier before the object name.
        if (!strncasecmp(p, "main", 4) && !inner(p[4]) && *d1_space(p + 4) == '.') p = d1_space(d1_space(p + 4) + 1);
        Buf id = { 0 };
        if (*p == '"' || *p == '`' || *p == '\'') {
            char quote = *p++;
            while (*p) {
                if (*p == quote && p[1] == quote) { web_push(&id, p, 1); p += 2; }
                else if (*p == quote) break;
                else web_push(&id, p++, 1);
            }
        } else if (*p == '[') {
            p++;
            web_push(&id, p, strcspn(p, "]"));
        } else {
            end = d1_word(p);
            web_push(&id, p, (size_t)(end - p));
        }
        bool match = id.data && !strcasecmp(id.data, name);
        free(id.data);
        if (match) return true;
    }
    return false;
}

// Work out the writable columns of the proposed CREATE TABLE in an empty, private SQLite database.
// The old table stays in D1 until the copy, rename and all the dependent definitions can commit together.
static bool d1_rebuild(Session *s, const Request *q, uint32_t at, D1Batch *b, const Statement *st, Result *r) {
    const char *table = st->values[0], *made = st->values[1];
    if (!table || !made) return d1_invalid(r);
    sqlite3 *db = NULL;
    sqlite3_stmt *create = NULL;
    bool ok = sqlite3_open(":memory:", &db) == SQLITE_OK &&
        sqlite3_prepare_v2(db, st->sql, -1, &create, NULL) == SQLITE_OK && create && sqlite3_step(create) == SQLITE_DONE;
    sqlite3_finalize(create);
    if (!ok) {
        sqlite3_close(db);
        return d1_fail(r, BQL_ERROR, "", "Check the new table definition before rebuilding it.");
    }
    Statement ask = { .sql =
        "SELECT 'column', name, '' FROM pragma_table_xinfo(?1) WHERE hidden = 0 "
        "UNION ALL SELECT type, name, sql FROM sqlite_schema WHERE tbl_name = ?1 AND type IN ('index','trigger') AND sql IS NOT NULL "
        "UNION ALL SELECT 'linked', m.name, '' FROM sqlite_schema m JOIN pragma_foreign_key_list(m.name) f "
        "WHERE m.type = 'table' AND m.name NOT LIKE '^_cf^_%' ESCAPE '^' AND f.\"table\" = ?1 COLLATE NOCASE AND f.on_delete <> 'NO ACTION' "
        "UNION ALL SELECT 'has_seq', '1', '' FROM sqlite_schema WHERE type = 'table' AND name = 'sqlite_sequence'",
        .params = 1, .values = &table, .expected = -1 };
    Buf body = { 0 }, reply = { 0 };
    ok = d1_statement(&body, &ask, true, r) && d1_post(s, &body, true, false, &reply, r);
    sqlite3_str *list = sqlite3_str_new(NULL);
    D1Batch after = { 0 };
    bool has_seq = false;
    if (ok) {
        D1Json root = d1_root(&reply);
        D1Json items = d1_items(d1_field(root, "result")), item = d1_next(&items);
        if (((D1 *)s->conn)->web.code >= 400 || d1_kind(d1_field(root, "success")) != 't') ok = d1_error(s, root, false, r);
        else if (d1_kind(d1_field(item, "success")) != 't') ok = d1_error(s, item, false, r);
        D1Json rows = d1_items(d1_field(d1_field(item, "results"), "rows")), row;
        while (ok && (row = d1_next(&rows)).p) {
            D1Json cells = d1_items(row);
            char *kind = d1_text(d1_next(&cells)), *name = d1_text(d1_next(&cells)), *def = d1_text(d1_next(&cells));
            if (!kind || !name || !def) ok = d1_invalid(r);
            else if (!strcmp(kind, "linked")) {
                if (!d1_dropped_earlier(q, at, "table", name))
                    ok = d1_fail(r, BQL_ERROR, "", "Dropping this table could change linked rows. Remove the delete rules before rebuilding it.");
            } else if (!strcmp(kind, "has_seq")) has_seq = true;
            else if (!strcmp(kind, "column")) {
                if (d1_has_writable_column(db, made, name))
                    sqlite3_str_appendf(list, "%s\"%w\"", sqlite3_str_length(list) ? "," : "", name);
            } else if (!d1_dropped_earlier(q, at, kind, name)) {
                ok = d1_add_sql(&after, def, r);
            }
            free(kind); free(name); free(def);
        }
    }
    sqlite3_close(db);
    free(body.data); free(reply.data);
    int64_t next_seq = ok && has_seq ? d1_ask_number(s, "SELECT seq FROM sqlite_sequence WHERE name = ?1", table, r, &ok) : 0;
    char *names = sqlite3_str_finish(list);
    if (ok && !names) ok = d1_fail(r, BQL_ERROR, "", "Keep at least one column from the old table.");
    if (ok) {
        char *copy = sqlite3_mprintf("INSERT INTO \"%w\" (%s) SELECT %s FROM \"%w\"", made, names, names, table);
        char *check = sqlite3_mprintf("SELECT CASE WHEN (SELECT count(*) FROM \"%w\") <> (SELECT count(*) FROM \"%w\") THEN json_extract('{}', 'bql_rebuild_rows') END", made, table);
        char *drop = sqlite3_mprintf("DROP TABLE \"%w\"", table);
        char *rename = sqlite3_mprintf("ALTER TABLE \"%w\" RENAME TO \"%w\"", made, table);
        ok = d1_add_sql(b, st->sql, r) && d1_add_sql(b, copy, r) && d1_add_sql(b, check, r) && d1_add_sql(b, drop, r) && d1_add_sql(b, rename, r);
        sqlite3_free(copy); sqlite3_free(check); sqlite3_free(drop); sqlite3_free(rename);
        if (ok && after.count) {
            web_say(&b->body, ",");
            web_push(&b->body, after.body.data, after.body.len);
            b->count += after.count;
        }
        if (ok && next_seq > 0) {
            char *seq = sqlite3_mprintf("UPDATE sqlite_sequence SET seq = max(seq, %lld) WHERE name = %Q", (long long)next_seq, table);
            ok = seq && d1_add_sql(b, seq, r);
            sqlite3_free(seq);
        }
    }
    sqlite3_free(names);
    free(after.body.data);
    return ok;
}

static void d1_run(Session *s, Request *q, Result *r) {
    if (q->flags & BQL_HAND) {
        result_fail(r, BQL_ERROR, "Cloudflare D1 runs each batch on its own, so open transactions are not supported here. Turn off Commit by hand, or run the statements together in one batch.");
        return;
    }
    bool read = q->flags & BQL_READ_ONLY, rebuild = !read && (q->flags & BQL_REBUILD);
    bool whole = !read && (q->flags & BQL_ALL_OR_NOTHING);
    D1Batch b = { .batch = whole };
    bool ok = true;
    int64_t broken = rebuild ? d1_ask_number(s, "SELECT count(*) FROM pragma_foreign_key_check", NULL, r, &ok) : 0;
    if (ok && rebuild) ok = d1_add_sql(&b, "PRAGMA defer_foreign_keys = ON", r) && d1_add_sql(&b, "PRAGMA legacy_alter_table = ON", r);
    for (uint32_t i = 0; ok && i < q->statements; i++) {
        r->failed_at = i;
        const Statement *st = &q->list[i];
        if (rebuild && st->params == 2 && !strncasecmp(st->sql, "create table", 12)) ok = d1_rebuild(s, q, i, &b, st, r);
        else {
            if (st->expected >= 0 && !read) b.batch = true;
            ok = d1_add(&b, st, i, read, r);
        }
        if (ok && !whole) {
            ok = d1_send(s, &b, q, i, 1, false, r);
            free(b.body.data);
            b = (D1Batch){ 0 };
        }
    }
    if (ok && whole) {
        r->failed_at = 0;
        if (rebuild) {
            char fk[140];
            snprintf(fk, sizeof fk, "SELECT CASE WHEN (SELECT count(*) FROM pragma_foreign_key_check) > %lld THEN json_extract('{}', 'bql_rebuild_fk') END", (long long)broken);
            // Clearing defer_foreign_keys after our explicit check lets SQLite commit renamed parent tables cleanly.
            ok = d1_add_sql(&b, "PRAGMA legacy_alter_table = OFF", r) && d1_add_sql(&b, fk, r) && d1_add_sql(&b, "PRAGMA defer_foreign_keys = OFF", r);
        }
        if (ok) ok = d1_send(s, &b, rebuild ? NULL : q, 0, rebuild ? 0 : q->statements, false, r);
    }
    if (ok) r->failed_at = 0;
    free(b.body.data);
    if (r->status == BQL_LOST || d1_stopped(s)) d1_close(s);
}

static bool d1_together_mode(Session *s, const char *all, uint32_t count, uint32_t *done, bool force, Result *r) {
    D1Batch b = { .batch = count > 1 };
    bool ok = true;
    *done = 0;
    for (uint32_t i = 0; ok && i < count; i++, all += strlen(all) + 1) ok = d1_add_sql(&b, all, r);
    if (ok) ok = d1_send(s, &b, NULL, 0, 0, force, r);
    if (ok) *done = count;
    free(b.body.data);
    return ok;
}

static bool d1_together(Session *s, const char *all, uint32_t count, uint32_t *done, Result *r) {
    return d1_together_mode(s, all, count, done, false, r);
}

static bool d1_row_error(const char *why) {
    return why && (strcasestr(why, "constraint") || strcasestr(why, "cannot store ") ||
        strcasestr(why, "datatype mismatch") || strcasestr(why, "too big"));
}

static bool d1_one(Session *s, Request *q, const Statement *st, Result *r) {
    (void)q;
    uint32_t done;
    return d1_together(s, st->sql, 1, &done, r);
}

static bool d1_far(const Session *s) { (void)s; return true; }

static bool d1_load_begin(Session *s, Load *l, Result *r) {
    if (!l->count || l->count > D1_PARAMS) return d1_fail(r, BQL_ERROR, "", "Choose from 1 to 100 columns for Cloudflare D1.");
    uint32_t done;
    if (*l->before && !d1_together(s, l->before, 1, &done, r)) return false;
    l->made = *l->before != 0;
    return true;
}

static void d1_bind(Buf *body, int as, const char *p, size_t n) {
    if (as == 0) web_say(body, "null");
    else if (as == 2) {
        Buf hex = { 0 };
        web_say(&hex, "");
        for (size_t i = 0; i < n; i++) {
            char pair[2];
            uint8_t b = (uint8_t)p[i];
            hex_of(pair, &b, 1);
            web_push(&hex, pair, 2);
        }
        json_text(body, hex.data, hex.len);
        free(hex.data);
    } else if (as == 3) {
        d1_emit_number(body, p, n, false, NULL);
    } else {
        json_text(body, p, n);
    }
}

typedef struct { int as; const char *p; size_t n; } D1Cell;

static void d1_read_row(const Load *l, uint32_t row, D1Cell *cells) {
    const char *p = l->rows.data + l->starts[l->from + row];
    for (uint32_t i = 0; i < l->count; i++) {
        cells[i].as = *p++;
        uint64_t n;
        memcpy(&n, p, 8);
        p += 8;
        cells[i].p = p;
        cells[i].n = (size_t)n;
        p += n;
    }
}

// Updates existing rows and inserts new ones atomically so omitted NOT NULL columns work on updates and fresh counts stay exact.
static bool d1_load_put(Session *s, Load *l, Result *r) {
    D1Batch b = { .batch = true };
    D1Cell cells[D1_PARAMS];
    bool ok = true;
    for (uint32_t at = 0; ok && at < l->many; at++) {
        d1_read_row(l, at, cells);
        Buf upd = { 0 }, ins = { 0 };
        buf_say(&upd, "UPDATE ");
        buf_say(&upd, l->table);
        buf_say(&upd, " SET ");
        uint32_t idx = 0;
        for (uint32_t i = 0; i < l->count; i++) {
            if (l->targets[i].key) continue;
            if (idx++) buf_say(&upd, ", ");
            buf_say(&upd, l->targets[i].name);
            buf_say(&upd, cells[i].as == 2 ? " = unhex(?)" : " = ?");
        }
        buf_say(&upd, " WHERE ");
        uint32_t k = 0;
        for (uint32_t i = 0; i < l->count; i++) {
            if (!l->targets[i].key) continue;
            if (k++) buf_say(&upd, " AND ");
            buf_say(&upd, l->targets[i].name);
            buf_say(&upd, cells[i].as == 2 ? " = unhex(?)" : " = ?");
        }
        buf_add(&upd, "", 1);
        if (upd.len - 1 > D1_SQL) { free(upd.data); ok = d1_fail(r, BQL_ERROR, "", "Shorten the table and column names for Cloudflare D1."); break; }
        d1_begin_item(&b);
        web_say(&b.body, "{\"sql\":");
        json_text(&b.body, upd.data, upd.len - 1);
        web_say(&b.body, ",\"params\":[");
        uint32_t pcount = 0;
        for (uint32_t i = 0; i < l->count; i++) {
            if (l->targets[i].key) continue;
            if (pcount++) web_say(&b.body, ",");
            d1_bind(&b.body, cells[i].as, cells[i].p, cells[i].n);
        }
        for (uint32_t i = 0; i < l->count; i++) {
            if (!l->targets[i].key) continue;
            if (pcount++) web_say(&b.body, ",");
            d1_bind(&b.body, cells[i].as, cells[i].p, cells[i].n);
        }
        web_say(&b.body, "]}");
        free(upd.data);

        load_names(l, &ins, "INSERT INTO ");
        buf_say(&ins, " SELECT ");
        for (uint32_t i = 0; i < l->count; i++) {
            char mark[24];
            if (i) buf_say(&ins, ", ");
            snprintf(mark, sizeof mark, cells[i].as == 2 ? "unhex(?%u)" : "?%u", i + 1);
            buf_say(&ins, mark);
        }
        buf_say(&ins, " WHERE NOT EXISTS (SELECT 1 FROM ");
        buf_say(&ins, l->table);
        buf_say(&ins, " WHERE ");
        k = 0;
        for (uint32_t i = 0; i < l->count; i++) {
            if (!l->targets[i].key) continue;
            char mark[24];
            if (k++) buf_say(&ins, " AND ");
            buf_say(&ins, l->targets[i].name);
            snprintf(mark, sizeof mark, cells[i].as == 2 ? " = unhex(?%u)" : " = ?%u", i + 1);
            buf_say(&ins, mark);
        }
        buf_say(&ins, ")");
        buf_add(&ins, "", 1);
        if (ins.len - 1 > D1_SQL) { free(ins.data); ok = d1_fail(r, BQL_ERROR, "", "Shorten the table and column names for Cloudflare D1."); break; }
        d1_begin_item(&b);
        web_say(&b.body, "{\"sql\":");
        json_text(&b.body, ins.data, ins.len - 1);
        web_say(&b.body, ",\"params\":[");
        for (uint32_t i = 0; i < l->count; i++) {
            if (i) web_say(&b.body, ",");
            d1_bind(&b.body, cells[i].as, cells[i].p, cells[i].n);
        }
        web_say(&b.body, "]}");
        free(ins.data);
    }
    if (ok) {
        web_say(&b.body, "]}");
        Buf reply = { 0 };
        ok = d1_post(s, &b.body, false, false, &reply, r);
        if (ok) {
            D1Json all = d1_root(&reply);
            if (((D1 *)s->conn)->web.code >= 400 || d1_kind(d1_field(all, "success")) != 't') ok = d1_error(s, all, false, r);
            else {
                D1Json items = d1_items(d1_field(all, "result")), item;
                uint32_t n = 0;
                uint64_t fresh = 0;
                while (ok && (item = d1_next(&items)).p) {
                    if (d1_kind(d1_field(item, "success")) != 't') ok = d1_error(s, item, false, r);
                    else if (n & 1) fresh += d1_changes(item);
                    n++;
                }
                if (ok && n != l->many * 2) ok = d1_invalid(r);
                if (ok) l->fresh += fresh;
            }
        }
        free(reply.data);
    }
    if (!ok) l->fatal = !d1_row_error(r->error);
    free(b.body.data);
    return ok;
}

static bool d1_load_send(Session *s, Load *l, Result *r) {
    uint32_t keys = 0;
    for (uint32_t i = 0; i < l->count; i++) if (l->targets[i].key) keys++;
    if (l->there == THERE_PUT && keys < l->count) return d1_load_put(s, l, r);
    D1Batch b = { .batch = true };
    Buf start = { 0 }, tail = { 0 };
    load_names(l, &start, "INSERT INTO ");
    buf_say(&start, " VALUES ");
    if (l->there == THERE_STAY || l->there == THERE_PUT) {
        buf_say(&tail, " ON CONFLICT (");
        load_each(l, &tail, KEYS, ",", "@");
        buf_say(&tail, ") DO NOTHING");
    }
    uint32_t per = D1_PARAMS / l->count;
    // Allow room for `unhex(?)` on every value in the worst case.
    while (per && start.len + tail.len + per * (9 * l->count + 2) > D1_SQL) per--;
    bool ok = per != 0;
    if (!ok) d1_fail(r, BQL_ERROR, "", "Shorten the table and column names for Cloudflare D1.");
    D1Cell cells[D1_PARAMS];
    for (uint32_t at = 0; ok && at < l->many; at += per) {
        uint32_t rows = l->many - at < per ? l->many - at : per;
        Buf sql = { 0 };
        buf_add(&sql, start.data, start.len);
        for (uint32_t i = 0; i < rows; i++) {
            d1_read_row(l, at + i, cells);
            buf_say(&sql, i ? ",(" : "(");
            for (uint32_t k = 0; k < l->count; k++) {
                if (k) buf_say(&sql, ",");
                buf_say(&sql, cells[k].as == 2 ? "unhex(?)" : "?");
            }
            buf_say(&sql, ")");
        }
        if (tail.len) buf_add(&sql, tail.data, tail.len);
        d1_begin_item(&b);
        web_say(&b.body, "{\"sql\":");
        json_text(&b.body, sql.data, sql.len);
        free(sql.data);
        web_say(&b.body, ",\"params\":[");
        for (uint32_t i = 0; i < rows; i++) {
            d1_read_row(l, at + i, cells);
            for (uint32_t k = 0; k < l->count; k++) {
                if (i || k) web_say(&b.body, ",");
                d1_bind(&b.body, cells[k].as, cells[k].p, cells[k].n);
            }
        }
        web_say(&b.body, "]}");
    }
    if (ok) ok = d1_send(s, &b, NULL, 0, 0, false, r);
    if (ok) l->fresh += r->affected;
    else l->fatal = !d1_row_error(r->error);
    free(start.data); free(tail.data); free(b.body.data);
    return ok;
}

static bool d1_load_end(Session *s, Load *l, Result *r, bool keep) {
    if (!keep && l->made && *l->undo) {
        uint32_t done;
        Result *undo = result_new();
        if (d1_together_mode(s, l->undo, 1, &done, true, undo)) l->in = 0;
        else d1_fail(r, BQL_ERROR, "undo", "Cloudflare D1 could not remove the new table. Check it before trying again.");
        result_drop(undo);
    }
    return keep;
}

static const Loader d1_loader = { 1 << 20, 100, d1_load_begin, d1_load_send, d1_load_end, d1_one, NULL, d1_far, d1_together };
const Engine d1_engine = { d1_open, d1_run, d1_close, d1_cancel, d1_cut, .loader = &d1_loader };
