// Talks to Convex. See `convex.h`.
#include "convex.h"
#include "begin.h"
#include "load.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static const About convex_about = { "Convex", "Convex", "Convex", 64, "Ask for fewer documents at once." };

void convex_say(Buf *out, const char *how, ...) {
    va_list all;
    va_start(all, how);
    int n = vsnprintf(NULL, 0, how, all);
    va_end(all);
    buf_room(out, (size_t)n + 1);
    va_start(all, how);
    vsnprintf(out->data + out->len, (size_t)n + 1, how, all);
    va_end(all);
    out->len += (size_t)n;
}

void convex_text(Buf *out, const char *text) { if (text) json_text(out, text, strlen(text)); else buf_say(out, "null"); }

// ---- why something failed

// Convex puts the number of the request before what happened, and where in its code that was behind it.
static char *plainly(char *why) {
    char *from = why, *cut;
    if (!strncmp(from, "[Request ID:", 12) && (cut = strchr(from, ']'))) from = cut + 1;
    while (*from == ' ') from++;
    if (!strncmp(from, "Server Error", 12) && from[12] == '\n') from += 13;
    if (!strncmp(from, "Uncaught ", 9)) from += 9;
    if (!strncmp(from, "Error: ", 7)) from += 7;
    if ((cut = strstr(from, "\n    at "))) *cut = 0;
    // What a document looks like and what it should look like follow in a part of their own.
    size_t n = strlen(from);
    while (n && isspace((unsigned char)from[n - 1])) from[--n] = 0;
    memmove(why, from, n + 1);
    return why;
}

// One line of what a validator says, such as the one behind `Path: `, up to the next of its kind.
static char *line_of(const char *why, const char *name, const char *until) {
    const char *from = strstr(why, name);
    if (!from) return NULL;
    from += strlen(name);
    const char *end = until ? strstr(from, until) : NULL;
    size_t n = end ? (size_t)(end - from) : strlen(from);
    while (n && isspace((unsigned char)from[n - 1])) n--;
    return copy_bytes((const uint8_t *)from, n);
}

// The schema of a project refuses a document in a few long sentences. This says the same about the field that is meant.
static bool against_schema(const char *why, Result *r) {
    if (!strstr(why, "does not match the schema")) return false;
    char *path = line_of(why, "\nPath: .", "\n"), *value = line_of(why, "\nValue: ", "\nValidator: "), *takes = line_of(why, "\nValidator: ", NULL);
    char *lacks = line_of(why, "missing the required field `", "`"), *extra = line_of(why, "contains extra field `", "`");
    Buf out = { 0 }, more = { 0 };
    if (lacks) convex_say(&out, "The document needs \"%s\"%s%s.", lacks, path ? " in " : "", path ? path : "");
    else if (extra) convex_say(&out, "The schema has no field \"%s\"%s%s.", extra, path ? " in " : "", path ? path : "");
    else if (path && value) convex_say(&out, "\"%s\" cannot be %.200s%s.", path, value, strlen(value) > 200 ? "…" : "");
    if (takes && out.len) convex_say(&more, "The schema of the project says %s", takes);
    buf_add(&out, "", 1);
    buf_add(&more, "", 1);
    bool told = out.len > 1;
    if (told) {
        service_fail(r, BQL_ERROR, "schema", out.data);
        if (!r->hint && more.len > 1) r->hint = copy_text(more.data);
    }
    free(path); free(value); free(takes); free(lacks); free(extra); free(out.data); free(more.data);
    return told;
}

static bool refused(Convex *c, Json message, Json data, Result *r) {
    char *why = json_string(json_kind(data) == '"' ? data : message);
    if (!why) return service_fail(r, BQL_ERROR, "", "Convex refused this without a reason.");
    // No text of a server may show the key again.
    if (strlen(c->session->password) >= 4 && strstr(why, c->session->password)) { free(why); return service_fail(r, BQL_ERROR, "", "Convex refused this."); }
    plainly(why);
    if (!strcmp(why, "Server Error")) { free(why); why = copy_text("The function failed. Convex hides the reason on a production deployment, and its logs have it."); }
    if (against_schema(why, r)) { free(why); return false; }
    char *more = strstr(why, "\n\n");
    if (more) *more = 0;
    service_fail(r, BQL_ERROR, "", why);
    if (more && !r->hint) r->hint = copy_text(more + 2);
    free(why);
    return false;
}

// Everything that is no answer of a function.
static bool turned_away(Convex *c, const Buf *reply, Result *r) {
    static const char *const names[] = { "code", "message" };
    int code = c->service.web.code;
    Json all = { reply->data, reply->data + reply->len }, f[2];
    json_fields(&all, names, f, 2);
    if (code == 401) return service_fail(r, BQL_LOST, "28P01", "Convex refused the deploy key. Check that it belongs to this deployment and was not deleted.");
    if (code == 403) {
        char *why = json_string(f[1]);
        service_fail(r, BQL_ERROR, "42501", why ? why : "The deploy key may not do this.");
        free(why);
        if (!r->hint) r->hint = copy_text("What a deploy key may do is set in the dashboard of Convex.");
        return false;
    }
    if (code == 404) return service_fail(r, BQL_LOST, "", "There is no Convex deployment at this address. Copy the whole Cloud URL from the settings of the deployment, with its region.");
    if (code == 413) return service_fail(r, BQL_ERROR, "", "This is too much at once for Convex. Split it into smaller parts.");
    if (code == 429 || code == 503) return service_fail(r, BQL_LOST, "", "Convex is busy. Try again in a moment.");
    if (json_is(f[0], "BadDeploymentState") || json_is(f[0], "DeploymentPaused")) return service_fail(r, BQL_LOST, "", "This deployment is paused. Resume it in the dashboard of Convex.");
    if (f[1].p) return refused(c, f[1], (Json){ 0 }, r);
    char why[100];
    snprintf(why, sizeof why, "Convex answered HTTP %d. Check the address.", code);
    return service_fail(r, code >= 500 ? BQL_LOST : BQL_ERROR, "", why);
}

static bool garbled(Result *r) { return service_fail(r, BQL_LOST, "", "This does not look like an answer of Convex. Check the address."); }

// ---- requests

bool convex_send(Convex *c, const char *path, const char *body, bool read, Buf *reply, Result *r) {
    // The one place that every change goes through.
    if (!read && (c->reading || c->trial)) return service_fail(r, BQL_ERROR, "8", c->trial ? "This was only a trial, so nothing was changed." : "This connection only reads right now, so nothing was changed.");
    Service *v = &c->service;
    v->address.path = path;
    v->address.path_len = strlen(path);
    reply->len = 0;
    if (!service_ask(c->session, v, "", body, read, false, reply, r)) return false;
    // A function that failed can also come with a number of its own.
    if (v->web.broken) return service_fail(r, BQL_LOST, "", read ? "Convex sent an incomplete answer. Try again." : "The answer of Convex broke off. The change may be done, so look before you run it again.");
    return v->web.code < 300 || v->web.code == 560 || turned_away(c, reply, r);
}

void convex_add(Asks *a, const char *path, const char *component, const char *args) {
    buf_say(&a->body, a->count++ ? ",{\"path\":" : "{\"path\":");
    convex_text(&a->body, path);
    if (component) { buf_say(&a->body, ",\"componentPath\":"); convex_text(&a->body, component); }
    buf_say(&a->body, ",\"args\":");
    buf_say(&a->body, args);
    buf_say(&a->body, ",\"format\":\"convex_encoded_json\"}");
}

bool convex_value(Convex *c, Json one, Json *value, Result *r) {
    static const char *const names[] = { "status", "value", "errorMessage", "errorData" };
    Json f[4], g[2];
    if (!json_fields(&one, names, f, 4)) return garbled(r);
    if (!json_is(f[0], "success")) return f[2].p || f[3].p ? refused(c, f[2], f[3], r) : garbled(r);
    // Some functions of Convex say that they did nothing while all seems well.
    static const char *const inner[] = { "success", "error" };
    Json in = f[1];
    if (json_kind(in) == '{' && json_fields(&in, inner, g, 2) && json_kind(g[0]) == 'f' && g[1].p) return refused(c, g[1], (Json){ 0 }, r);
    *value = f[1];
    return true;
}

bool convex_ask(Convex *c, Asks *a, const char *kind, bool read, Buf *reply, Json *values, Result *r) {
    char path[40];
    Buf body = { 0 };
    bool many = a->count > 1;
    snprintf(path, sizeof path, "/api/%s", many ? "query_batch" : kind);
    if (many) buf_say(&body, "{\"queries\":[");
    buf_add(&body, a->body.data, a->body.len);
    if (many) buf_say(&body, "]}");
    buf_add(&body, "", 1);
    bool ok = convex_send(c, path, body.data, read, reply, r);
    free(body.data);
    Json all = { reply->data, reply->data + reply->len };
    if (ok && !many) ok = convex_value(c, all, values, r);
    else if (ok) {
        Json list = json_get(all, "results");
        ok = json_into(&list, '[');
        for (uint32_t i = 0; ok && i < a->count; i++) {
            values[i] = (Json){ 0 };
            if (!json_more(&list, ']')) { ok = false; break; }
            Result *own = result_new();
            convex_value(c, json_next(&list), &values[i], own);
            result_drop(own);
        }
        if (!ok) garbled(r);
    }
    free(a->body.data);
    *a = (Asks){ 0 };
    return ok;
}

bool convex_call(Convex *c, const char *kind, const char *path, const char *component, const char *args, bool read, Buf *reply, Json *value, Result *r) {
    Asks one = { 0 };
    convex_add(&one, path, component, args);
    return convex_ask(c, &one, component ? "function" : kind, read, reply, value, r);
}

// ---- the engine

static const char *type_of(void *who, const char *table, const char *column) {
    Convex *c = who;
    Table *t = convex_table(c, table);
    for (uint32_t i = 0; t && i < t->count; i++) if (!strcmp(t->fields[i].as, column)) return t->fields[i].word;
    return NULL;
}

static void convex_close(Session *s) {
    pthread_mutex_lock(&s->lock);
    Convex *c = s->conn;
    s->conn = NULL;
    pthread_mutex_unlock(&s->lock);
    if (!c) return;
    wire_close(&c->service.web.wire);
    convex_undo(c);
    convex_statement_over(c);
    convex_answered(c);
    convex_forget(c);
    if (c->why) result_drop(c->why);
    for (uint32_t i = 0; i < c->news_count; i++) { free(c->news[i].table); free(c->news[i].name); }
    free(c->news);
    free(c->changes);
    free(c);
}

static void convex_cancel(Session *s) { if (s->conn) service_cancel(s->conn); }
static void convex_cut(Session *s) { if (s->conn) service_cut(s->conn); }

static bool convex_open(Session *s, Result *r) {
    Convex *c = calloc(1, sizeof *c);
    if (!c) abort();
    c->service.about = &convex_about;
    c->service.web.wire.fd = -1;
    c->session = s;
    c->rows.type = c->shape.type = type_of;
    c->rows.who = c->shape.who = c;
    if (!service_key(s, &c->service, "a deploy key", r)) { free(c); return false; }
    if (!service_address(s, &c->service.address, "")) { free(c); return service_fail(r, BQL_ERROR, "", "Enter the Cloud URL of the deployment, such as https://happy-otter-123.convex.cloud."); }
    pthread_mutex_lock(&s->lock);
    s->conn = c;
    pthread_mutex_unlock(&s->lock);
    if (convex_look(c, r)) return true;
    convex_close(s);
    return false;
}

// What asks about tables, and not for their rows.
static bool about_tables(const char *sql) {
    static const char *const words[] = { "sqlite_schema", "sqlite_master", "pragma", "_convex_" };
    for (size_t i = 0; i < sizeof words / sizeof *words; i++)
        for (const char *p = sql; *p; p++) if ((*p | 32) == *words[i] || *p == *words[i]) if (!sqlite3_strnicmp(p, words[i], (int)strlen(words[i]))) return true;
    return false;
}

static bool one_as(Convex *c, Request *q, const Statement *st, Result *r) {
    bool about = about_tables(st->sql), ok;
    if (about && convex_stale(c) && sqlite3_get_autocommit(c->rows.here) && !convex_look(c, r)) return false;
    if (about && c->session->agent && strcasestr(st->sql, "_convex_variables")) return service_fail(r, BQL_ERROR, "hidden", "The values of variables are often keys, so agents never see them. Their names are in _convex_variable_names.");
    if (about && q->hides && strcasestr(st->sql, "_convex_logs")) return service_fail(r, BQL_ERROR, "hidden", "Personal data is hidden here, and functions may write some of it into the logs. Show the data first.");
    if (about && !convex_lists(c, st->sql, r)) return false;
    if (!about && convex_called(c, q, st, r, &ok)) return ok;
    if (!about && convex_scripted(c, q, st, r, &ok)) return ok;
    if (!about && convex_table_made(c, st->sql, r, &ok)) { if (ok) ok = convex_look(c, r); return ok; }
    for (bool again = false, dug = false;; again = true) {
        if (c->why) result_drop(c->why);
        c->why = NULL;
        c->grown = false;
        ok = lite_one(about ? &c->shape : &c->rows, q, st, r);
        convex_statement_over(c);
        // A field that few documents have is looked for where somebody asks for it by its name.
        if (!ok && !about && !dug && !r->rows && r->error && !strncmp(r->error, "no such column", 14) && sqlite3_get_autocommit(c->rows.here)) {
            dug = true;
            if (convex_dig(c, st->sql) && convex_look(c, r)) { result_forget(r); continue; }
        }
        // A document had a field that nobody knew of, so its column is missing in the answer.
        if (!ok || again || !c->grown || r->flow || !c->reading || !sqlite3_get_autocommit(c->rows.here)) break;
        if (!convex_look(c, r)) return false;
        result_columns(r, 0);
    }
    if (ok || !c->why || !c->why->error) return ok;
    result_fail(r, c->why->status, c->why->error);
    free(r->code);
    free(r->hint);
    r->code = c->why->code;
    r->hint = c->why->hint;
    c->why->code = c->why->hint = NULL;
    r->position = 0;
    return false;
}

static bool one(Convex *c, Request *q, const Statement *st, Result *r) {
    char *sql = NULL;
    const char *wrong;
    Statement as = *st;
    if (!strcasestr(st->sql, "unset")) return one_as(c, q, st, r);
    if (!convex_lacking(st->sql, &sql, &wrong)) return service_fail(r, BQL_ERROR, "", wrong);
    if (sql) as.sql = sql;
    bool ok = one_as(c, q, &as, r);
    free(sql);
    return ok;
}

static void convex_run(Session *s, Request *q, Result *r) {
    Convex *c = s->conn;
    bool read = q->flags & BQL_READ_ONLY, trial = q->flags & BQL_TRIAL, whole = !read && (q->flags & (BQL_ALL_OR_NOTHING | BQL_TRIAL));
    if (q->flags & BQL_HAND) {
        service_fail(r, BQL_ERROR, "", "Convex cannot keep a transaction open. Turn off Commit by hand, or run the statements from begin to commit together.");
        return;
    }
    if (q->flags & BQL_HEAR) { convex_hear(c, q, r); return; }
    c->reading = read;
    c->trial = trial;
    // A table is made by itself, so there is nothing that could be held together with it.
    if (whole && q->statements == 1 && !trial) whole = false;
    bool ok = !whole || sqlite3_exec(c->rows.here, "BEGIN", NULL, NULL, NULL) == SQLITE_OK;
    c->together = whole;
    uint32_t i = 0;
    for (; ok && i < q->statements; i++) {
        const Statement *st = &q->list[i];
        ok = whole && convex_ends(st->sql) ? service_fail(r, BQL_ERROR, "", "These statements run together already, so nothing was changed. Leave out the one that begins or ends a transaction.") : one(c, q, st, r);
        if (ok && st->expected >= 0 && r->affected != (uint64_t)st->expected) {
            char text[200];
            snprintf(text, sizeof text, "This would have changed %llu %s instead of %lld, so nothing was changed. The document may have been changed or deleted by someone else.",
                     (unsigned long long)r->affected, r->affected == 1 ? "document" : "documents", (long long)st->expected);
            ok = service_fail(r, BQL_ERROR, "conflict", text);
        }
        if (!ok) break;
        result_step(s, q, r, i);
    }
    r->failed_at = ok ? 0 : i;
    if (!sqlite3_get_autocommit(c->rows.here)) {
        // A transaction that somebody began and did not end is not kept either.
        bool left = ok && !whole;
        if (ok && whole && !trial) {
            if (c->why) result_drop(c->why);
            c->why = NULL;
            ok = sqlite3_exec(c->rows.here, "COMMIT", NULL, NULL, NULL) == SQLITE_OK;
            if (!ok && c->why && c->why->error) {
                service_fail(r, c->why->status, c->why->code ? c->why->code : "", c->why->error);
                if (c->why->hint) { free(r->hint); r->hint = copy_text(c->why->hint); }
            } else if (!ok) service_fail(r, BQL_ERROR, "", sqlite3_errmsg(c->rows.here));
        }
        if (!sqlite3_get_autocommit(c->rows.here)) sqlite3_exec(c->rows.here, "ROLLBACK", NULL, NULL, NULL);
        convex_undo(c);
        if (left) service_fail(r, BQL_ERROR, "", "Convex cannot keep a transaction open, so nothing was changed. Run the statements from begin to commit together.");
    }
    if (r->status == BQL_LOST || service_stopped(s)) convex_close(s);
}

const Engine convex_engine = { convex_open, convex_run, convex_close, convex_cancel, convex_cut, .loader = &convex_loader, .speaks = 's', .title = "Convex", .lasting = true, .tries = true };
