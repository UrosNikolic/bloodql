// Trino over HTTP. A statement is sent once, and its answer comes in pages, each with the address of the next one.
#include "reading.h"
#include "service.h"
#include "trino.h"
#include "trino_browser.h"
#include "walk.h"

#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static const About trino_about = { "Trino", "The server", NULL, 256, "Add a LIMIT to narrow the result." };

// What a session has on the server stays with us, and goes along with every statement.
typedef struct Kept {
    struct Kept *next;
    char *name, *value;
} Kept;

typedef struct {
    Service service;
    // Who asks, with the password or token when there is one. It never leaves for another host.
    char *who;
    // Signed in on a page, with which server and user, the token that came of it, and where the server sends somebody without one.
    bool browser, password_too;
    Place place;
    char *token, *page, *asks;
    char *catalog, *schema, *transaction, *user;
    Kept *settings, *roles, *prepared;
    // Where the rest of the running answer is. Another thread reads it to stop the statement, with the lock of the session held.
    char next[1024];
    // What cleans up goes on after a stop.
    bool last;
} Trino;

enum { PAGE_NEXT, PAGE_COLUMNS, PAGE_DATA, PAGE_ERROR, PAGE_TYPE, PAGE_COUNT, PAGE_STATS, PAGE_WARNINGS, PAGE_FIELDS };
static const char *const page_names[] = { "nextUri", "columns", "data", "error", "updateType", "updateCount", "stats", "warnings" };
enum { WRONG_MESSAGE, WRONG_NAME, WRONG_PLACE, WRONG_FIELDS };
static const char *const wrong_names[] = { "message", "errorName", "errorLocation" };

// ---- what the session keeps

static void swap(char **into, const char *value) {
    char *fresh = value ? copy_text(value) : NULL;
    free(*into);
    *into = fresh;
}

static void forget(Kept **list, const char *name) {
    for (Kept **at = list; *at; at = &(*at)->next) {
        if (strcmp((*at)->name, name) != 0) continue;
        Kept *gone = *at;
        *at = gone->next;
        free(gone->name);
        free(gone->value);
        free(gone);
        return;
    }
}

static void forget_all(Kept **list) { while (*list) forget(list, (*list)->name); }

// Takes `name=value` as it came. The value goes back as it is, so it is never taken apart.
static void keep(Kept **list, const char *pair) {
    const char *is = strchr(pair, '=');
    if (!is) return;
    char *name = strndup(pair, (size_t)(is - pair));
    Kept *one = calloc(1, sizeof *one);
    if (!name || !one) abort();
    forget(list, name);
    *one = (Kept){ *list, name, copy_text(is + 1) };
    *list = one;
}

// `Bearer x_redirect_server="https://…", x_token_server="https://…"`
static void challenged(char **into, const char *value, const char *name) {
    const char *at = strcasestr(value, name), *from = at ? strchr(at, '"') : NULL, *to = from ? strchr(from + 1, '"') : NULL;
    if (!to) return;
    free(*into);
    *into = strndup(from + 1, (size_t)(to - from - 1));
    if (!*into) abort();
}

static void heard(void *to, const char *name, const char *value) {
    Trino *t = to;
    if (!strcasecmp(name, "WWW-Authenticate")) {
        challenged(&t->page, value, "x_redirect_server=");
        challenged(&t->asks, value, "x_token_server=");
        if (!strncasecmp(value, "Basic", 5)) t->password_too = true;
        return;
    }
    if (strncasecmp(name, "X-Trino-", 8) != 0) return;
    name += 8;
    if (!strcasecmp(name, "Set-Catalog")) swap(&t->catalog, value);
    else if (!strcasecmp(name, "Set-Schema")) swap(&t->schema, value);
    else if (!strcasecmp(name, "Set-Session")) keep(&t->settings, value);
    else if (!strcasecmp(name, "Clear-Session")) forget(&t->settings, value);
    else if (!strcasecmp(name, "Set-Role")) keep(&t->roles, value);
    else if (!strcasecmp(name, "Added-Prepare")) keep(&t->prepared, value);
    else if (!strcasecmp(name, "Deallocated-Prepare")) forget(&t->prepared, value);
    else if (!strcasecmp(name, "Started-Transaction-Id")) swap(&t->transaction, value);
    else if (!strcasecmp(name, "Clear-Transaction-Id")) swap(&t->transaction, NULL);
    else if (!strcasecmp(name, "Set-Authorization-User")) swap(&t->user, value);
    else if (!strcasecmp(name, "Reset-Authorization-User")) swap(&t->user, NULL);
}

// ---- asking

// A line break in a name could add headers of its own.
static void head(Buf *b, const char *name, const char *before, const char *value) {
    buf_say(b, "X-Trino-");
    buf_say(b, name);
    buf_say(b, ": ");
    if (before) { buf_say(b, before); buf_say(b, "="); }
    for (const char *p = value; *p; p++) if ((unsigned char)*p >= 32 && *p != 127) buf_add(b, p, 1);
    buf_say(b, "\r\n");
}

static char *heads(Session *s, Trino *t, bool first) {
    Buf b = { 0 };
    // Room before the password is copied, so that growing never leaves a copy behind.
    buf_room(&b, strlen(t->who) + 4096);
    buf_say(&b, t->who);
    char *user = wire_setting(s->target, "user", "");
    head(&b, "User", NULL, t->user ? t->user : user);
    if (t->user) head(&b, "Original-User", NULL, user);
    free(user);
    if (first) {
        head(&b, "Source", NULL, "BloodQL");
        head(&b, "Client-Capabilities", NULL, "PATH,PARAMETRIC_DATETIME,PARAMETRIC_INTERVAL,NUMBER,VARIANT,SESSION_AUTHORIZATION");
        head(&b, "Transaction-Id", NULL, t->transaction ? t->transaction : "NONE");
        if (t->catalog && *t->catalog) head(&b, "Catalog", NULL, t->catalog);
        if (t->schema && *t->schema) head(&b, "Schema", NULL, t->schema);
        for (Kept *k = t->settings; k; k = k->next) head(&b, "Session", k->name, k->value);
        for (Kept *k = t->roles; k; k = k->next) head(&b, "Role", k->name, k->value);
        for (Kept *k = t->prepared; k; k = k->next) head(&b, "Prepared-Statement", k->name, k->value);
    }
    buf_add(&b, "", 1);
    return b.data;
}

static void point(Session *s, Trino *t, const char *path) {
    pthread_mutex_lock(&s->lock);
    snprintf(t->next, sizeof t->next, "%s", path);
    pthread_mutex_unlock(&s->lock);
}

// Only the path of the next page counts. The server often does not know by which name, or through which tunnel, we came.
static bool follow(Session *s, Trino *t, Json uri) {
    char *text = json_string(uri), *path = text ? strstr(text, "://") : NULL;
    path = path ? strchr(path + 3, '/') : NULL;
    bool ok = path && strlen(path) < sizeof t->next && !path[strcspn(path, " \r\n")];
    if (ok) point(s, t, path);
    free(text);
    return ok;
}

static void bear(Trino *t, const char *token) {
    Buf b = { 0 };
    // Room first, so that growing never leaves a copy behind.
    buf_room(&b, strlen(token) + 40);
    buf_say(&b, "Authorization: Bearer ");
    buf_say(&b, token);
    buf_say(&b, "\r\n");
    buf_add(&b, "", 1);
    if (t->who) OPENSSL_cleanse(t->who, strlen(t->who));
    free(t->who);
    t->who = b.data;
}

// The server wants to know who this is, or no longer takes the token. True when there is a new one.
static bool sign_in(Session *s, Trino *t, Result *r) {
    if (!t->asks) return service_fail(r, BQL_LOST, "browser", "This Trino server has no sign-in in the browser. Choose a password or a token in the connection settings.");
    char *page = t->page ? t->page : copy_text(""), *asks = t->asks;
    t->page = t->asks = NULL;
    char *token = browser_sign_in(s, &t->service, &t->place, page, asks, t->token, r);
    free(page);
    free(asks);
    if (!token) return false;
    bear(t, token);
    if (t->token) OPENSSL_cleanse(t->token, strlen(t->token));
    free(t->token);
    t->token = token;
    return true;
}

// One journey. A balancer in front of the server may be busy for a moment, and asking for a page again is always safe.
static bool journey(Session *s, Trino *t, const char *path, const char *sql, bool read, bool force, Buf *reply, Result *r) {
    Service *v = &t->service;
    char *more = heads(s, t, sql != NULL);
    bool ok = false, signed_in = false;
    for (int go = 1;; go++) {
        reply->len = 0;
        v->address.path = path;
        v->address.path_len = strlen(path);
        // The server takes a statement at once and answers with where it is. Without that nobody could stop it.
        if (sql) service_hold(s, v, true);
        ok = service_ask(s, v, more, sql, read || !sql, force, reply, r);
        if (sql) service_hold(s, v, false);
        int code = v->web.code;
        // What was refused for this never ran, so it is asked again with the new token.
        if (ok && code == 401 && t->browser && !force && !signed_in) {
            if (!(ok = signed_in = sign_in(s, t, r))) break;
            OPENSSL_cleanse(more, strlen(more));
            free(more);
            more = heads(s, t, sql != NULL);
            continue;
        }
        bool busy = code == 429 || code == 502 || code == 503 || code == 504;
        // A change that a balancer lost may still have reached the server, so only a refusal for being busy is tried again.
        if (!ok || !busy || force || go == 20 || (sql && !read && code != 429 && code != 503)) break;
        int wait = v->web.wait ? (int)(v->web.wait < 30 ? v->web.wait : 30) * 1000 : go * 100;
        for (; wait > 0 && !service_stopped(s); wait -= 50) poll(NULL, 0, 50);
        if (service_stopped(s)) { ok = service_fail(r, BQL_CANCELLED, "", "Stopped."); break; }
    }
    OPENSSL_cleanse(more, strlen(more));
    free(more);
    if (!ok) return false;
    buf_add(reply, "", 1);
    reply->len--;
    int code = v->web.code;
    if (code == 200) return true;
    if (code == 401 || code == 403) {
        const char *why = "Trino refused the user name, password or token.";
        if (t->browser) why = "Trino does not let this account in. Sign in as somebody else in the connection settings.";
        else if (!*s->password && t->asks) why = t->password_too ? "This Trino server wants to know who you are. Enter a password or choose Browser in the connection settings." : "People sign in to this Trino server in the browser. Choose Browser in the connection settings.";
        else if (!*s->password) why = "This Trino server wants to know who you are. Enter a password or a token in the connection settings.";
        else if (code == 403) why = "Trino does not let this user in.";
        return service_fail(r, BQL_LOST, t->browser || (!*s->password && t->asks) ? "browser" : *s->password ? "28P01" : "password", why);
    }
    char why[400];
    // `Error 400 Bad Request: SQL statement is empty`
    char *tells = strncmp(reply->data, "Error ", 6) == 0 ? strstr(reply->data, ": ") : NULL;
    if (tells) snprintf(why, sizeof why, "%.300s.", tells + 2);
    else if (code == 404 && sql) snprintf(why, sizeof why, "The server did not answer the way Trino does. Check the host and the port.");
    else if (code == 404 || code == 410) snprintf(why, sizeof why, "Trino no longer has this answer. Run it again.");
    else snprintf(why, sizeof why, "The server answered with status %d.", code);
    return service_fail(r, BQL_ERROR, "", why);
}

// ---- reading an answer

// `line 2:7: Column 'x' cannot be resolved` says the place twice, and the editor shows it already.
static bool complain(Json error, const char *sql, Result *r) {
    Json f[WRONG_FIELDS];
    json_fields(&error, wrong_names, f, WRONG_FIELDS);
    char *said = json_string(f[WRONG_MESSAGE]), *name = json_string(f[WRONG_NAME]), *text = said ? said : "Trino refused the statement.";
    unsigned long row = 0, column = 0;
    int skip = 0;
    if (sscanf(text, "line %lu:%lu: %n", &row, &column, &skip) == 2 && skip) text += skip;
    if (name && !strcmp(name, "AUTOCOMMIT_WRITE_CONFLICT")) text = "This catalog cannot change anything inside a transaction. Run the statement by itself.";
    // The parser lists every word that could have come instead.
    char *words = strstr(text, ". Expecting: ");
    if (words && strlen(words) > 90) words[1] = 0;
    bool stopped = name && (!strcmp(name, "USER_CANCELED") || !strcmp(name, "ADMINISTRATIVELY_KILLED"));
    service_fail(r, stopped ? BQL_CANCELLED : BQL_ERROR, name ? name : "", text);
    if (row && sql) {
        uint32_t letters = 1;
        const char *p = sql;
        for (unsigned long at = 1; at < row && *p; p++) { at += *p == '\n'; letters += ((unsigned char)*p & 0xc0) != 0x80; }
        letters += (uint32_t)column - 1;
        r->position = letters;
    }
    free(said);
    free(name);
    return false;
}

static const char HEX[] = "0123456789abcdef";

static bool has_fields(const char *type) { return strstr(type, "row(") != NULL; }

static void put(Result *r, const char *type, Json v) {
    char kind = json_kind(v);
    size_t n = (size_t)(v.end - v.p);
    if (!kind || kind == 'n') { result_value(r, "", 0, true); return; }
    if ((kind == '[' || kind == '{') && has_fields(type)) {
        Buf out = { 0 };
        trino_named(&out, type, v.p, n);
        result_value(r, out.data, out.len, false);
        free(out.data);
        return;
    }
    if (kind != '"') { result_value(r, v.p, n, false); return; }
    if (strcmp(type, "varbinary") != 0) {
        // Most texts have nothing to undo.
        if (!memchr(v.p + 1, '\\', n - 2)) { result_value(r, v.p + 1, n - 2, false); return; }
        Buf plain = { 0 };
        json_plain(&plain, v.p + 1, n - 2);
        result_value(r, plain.data ? plain.data : "", plain.len, false);
        free(plain.data);
        return;
    }
    Buf raw = { 0 }, out = { 0 };
    json_plain(&raw, v.p + 1, n - 2);
    buf_room(&out, raw.len * 2 + 8);
    unsigned char *bytes = malloc(raw.len / 4 * 3 + 4);
    if (!bytes) abort();
    int len = raw.len ? EVP_DecodeBlock(bytes, (unsigned char *)raw.data, (int)raw.len) : 0;
    if (len > 0 && raw.data[raw.len - 1] == '=') len -= raw.len > 1 && raw.data[raw.len - 2] == '=' ? 2 : 1;
    buf_say(&out, "\\x");
    for (int i = 0; i < len; i++) { out.data[out.len++] = HEX[bytes[i] >> 4]; out.data[out.len++] = HEX[bytes[i] & 15]; }
    result_value(r, out.data, out.len, false);
    free(bytes);
    free(raw.data);
    free(out.data);
}

static void columns(Result *r, Json list) {
    static const char *const names[] = { "name", "type" };
    uint32_t n = 0;
    Json count = list;
    if (json_into(&count, '[')) while (json_more(&count, ']')) { if (!json_next(&count).p) break; n++; }
    if (!n) return;
    result_columns(r, n);
    json_into(&list, '[');
    for (uint32_t i = 0; i < n && json_more(&list, ']'); i++) {
        Json one = json_next(&list), f[2];
        json_fields(&one, names, f, 2);
        char *name = json_string(f[0]), *type = json_string(f[1]);
        r->names[i] = name ? name : copy_text("");
        r->types[i] = type ? type : copy_text("");
    }
}

// False when no more rows are wanted.
static bool rows(Request *q, Result *r, Json list) {
    if (!json_into(&list, '[')) return true;
    while (json_more(&list, ']')) {
        if (q->max_rows && r->rows >= q->max_rows) { r->truncated = true; return false; }
        Json row = json_next(&list);
        if (!json_into(&row, '[')) return true;
        for (uint32_t i = 0; i < r->columns; i++) put(r, r->types[i], json_more(&row, ']') ? json_next(&row) : (Json){ 0 });
        if (r->truncated) return false;
    }
    return true;
}

static uint64_t number(Json v) { return v.p ? strtoull(v.p, NULL, 10) : 0; }

// Whether a change answers with nothing but its count. Looking after a table has more to say, as names with numbers.
static bool only_count(Json list) {
    uint32_t n = 0;
    bool count = false;
    if (!json_into(&list, '[')) return true;
    while (json_more(&list, ']')) {
        char *name = json_string(json_get(json_next(&list), "name"));
        count = name && !strcmp(name, "rows");
        n++;
        free(name);
    }
    return n == 0 || (n == 1 && count);
}

// Tells the server that nobody waits for the rest.
static void let_go(Session *s, Trino *t) {
    Buf none = { 0 };
    Result *said = result_new();
    char path[sizeof t->next];
    snprintf(path, sizeof path, "%s", t->next);
    point(s, t, "");
    if (*path) {
        t->service.web.method = "DELETE ";
        journey(s, t, path, NULL, true, service_stopped(s), &none, said);
        t->service.web.method = NULL;
    }
    result_drop(said);
    free(none.data);
}

// Runs one statement to its end.
static bool ask(Session *s, Request *q, const char *sql, bool read, Result *r) {
    Trino *t = s->conn;
    Buf page = { 0 };
    bool ok = journey(s, t, "/v1/statement", sql, read, t->last, &page, r), change = false;
    s->seen_rows = s->seen_all = 0;
    while (ok) {
        Json all = { page.data, page.data + page.len }, f[PAGE_FIELDS];
        if (!json_fields(&all, page_names, f, PAGE_FIELDS)) { ok = service_fail(r, BQL_LOST, "", "The server did not answer the way Trino does. Check the host and the port."); break; }
        if (json_kind(f[PAGE_ERROR]) == '{') { ok = complain(f[PAGE_ERROR], sql, r); break; }
        if (json_kind(f[PAGE_TYPE]) == '"') {
            change = true;
            free(r->command);
            r->command = json_string(f[PAGE_TYPE]);
        }
        if (json_kind(f[PAGE_COUNT]) && json_kind(f[PAGE_COUNT]) != 'n') r->affected = number(f[PAGE_COUNT]);
        if (!r->columns && json_kind(f[PAGE_COLUMNS]) == '[' && !(change && only_count(f[PAGE_COLUMNS]))) columns(r, f[PAGE_COLUMNS]);
        if (s->listens && json_kind(f[PAGE_STATS]) == '{') { s->seen_rows = number(json_get(f[PAGE_STATS], "processedRows")); session_wake(); }
        bool more = json_kind(f[PAGE_NEXT]) == '"';
        if (more && !follow(s, t, f[PAGE_NEXT])) { ok = service_fail(r, BQL_LOST, "", "Trino sent an address for the next page that cannot be right."); break; }
        if (r->columns && !rows(q, r, f[PAGE_DATA])) { if (more) let_go(s, t); break; }
        if (!more) {
            Json warnings = f[PAGE_WARNINGS];
            if (json_into(&warnings, '[')) while (json_more(&warnings, ']')) {
                char *said = json_string(json_get(json_next(&warnings), "message"));
                if (said) session_note(s, 'w', said);
                free(said);
            }
            break;
        }
        char path[sizeof t->next];
        snprintf(path, sizeof path, "%s", t->next);
        ok = journey(s, t, path, NULL, true, t->last, &page, r);
        if (!ok && r->status == BQL_CANCELLED) let_go(s, t);
    }
    point(s, t, "");
    free(page.data);
    if (ok && !change) r->affected = r->rows;
    return ok;
}

// ---- statements

static void text(Buf *b, const char *value) {
    buf_say(b, "'");
    for (; *value; value++) { if (*value == '\'') buf_say(b, "'"); buf_add(b, value, 1); }
    buf_say(b, "'");
}

// Whether the statement begins like a question. The server refuses writing on its own as well, but a procedure is no writing to it.
static bool questions(const char *sql) {
    static const char *const words[] = { "select", "with", "table", "values", "show", "describe", "desc", "explain", "use", NULL };
    const char *p = sql;
    size_t n = 0;
    do p = over_space(p, 'r'); while (*p == '(' && p++);
    while (isalnum((unsigned char)p[n]) || p[n] == '_') n++;
    return named(p, n, words);
}

// Something of ours around the statement. Its answer is of no interest, and `r` only hears why it failed.
static bool aside(Session *s, const char *sql, Result *r) {
    Request q = { .max_rows = 1 };
    Result *said = result_new();
    bool ok = ask(s, &q, sql, true, said);
    if (!ok && r) service_fail(r, said->status, said->code ? said->code : "", said->error);
    result_drop(said);
    return ok;
}

static bool one(Session *s, Request *q, const Statement *st, Result *r) {
    Trino *t = s->conn;
    bool read = (q->flags & BQL_READ_ONLY) != 0, ours = (q->flags & BQL_OURS) != 0;
    const char *no = !read ? NULL : questions(st->sql) ? reaches_out(st->sql, 'r', false, false, s->agent) : "Only reading is allowed here, and this statement does more than read.";
    if (no) return service_fail(r, BQL_ERROR, "reading", no);
    // The server takes no semicolon at the end.
    size_t len = strlen(st->sql);
    while (len && (st->sql[len - 1] == ';' || isspace((unsigned char)st->sql[len - 1]))) len--;
    Buf sql = { 0 };
    if (st->params) {
        char *whole = strndup(st->sql, len);
        if (!whole) abort();
        buf_say(&sql, "EXECUTE IMMEDIATE ");
        text(&sql, whole);
        buf_say(&sql, " USING ");
        free(whole);
        for (uint32_t i = 0; i < st->params; i++) {
            if (i) buf_say(&sql, ", ");
            if (st->values[i]) text(&sql, st->values[i]); else buf_say(&sql, "NULL");
        }
    } else buf_add(&sql, st->sql, len);
    buf_add(&sql, "", 1);
    // In such a transaction the server itself refuses to write. What the app asks on its own goes without the two journeys.
    bool guarded = read && !ours && !t->transaction;
    bool ok = !guarded;
    if (guarded) {
        ok = aside(s, "START TRANSACTION READ ONLY", r);
        // Without it nothing keeps the statement from writing, so it does not run.
        if (ok && !t->transaction) ok = service_fail(r, BQL_ERROR, "reading", "Trino opened no transaction for reading, so nothing was run.");
    }
    ok = ok && ask(s, q, sql.data, read, r);
    if (guarded && t->transaction) {
        if (s->conn && !service_stopped(s)) aside(s, "ROLLBACK", NULL);
        // The server ends it by itself when it hears nothing more.
        swap(&t->transaction, NULL);
    }
    s->open = t->transaction != NULL;
    free(sql.data);
    return ok;
}

bool trino_say(Session *s, const char *sql, bool last, Result *r) {
    Trino *t = s->conn;
    if (!t) return service_fail(r, BQL_LOST, "", "The connection to Trino is gone.");
    Request q = { .max_rows = 1 };
    t->last = last;
    bool ok = ask(s, &q, sql, false, r);
    if (s->conn) t->last = false;
    return ok;
}

static void trino_run(Session *s, Request *q, Result *r) {
    // Hardly any catalog changes something in a transaction, so statements run one after another and the first failure ends it.
    for (uint32_t i = 0; i < q->statements; i++) {
        const Statement *st = &q->list[i];
        if (!(q->flags & BQL_READ_ONLY)) s->stage = 2;
        // What the statement before it counted says nothing about this one.
        if (i) { result_columns(r, 0); r->affected = 0; }
        bool ok = one(s, q, st, r);
        if (ok && st->expected >= 0 && r->affected != (uint64_t)st->expected) {
            bool many = r->columns && r->rows > (uint64_t)st->expected;
            ok = service_fail(r, BQL_ERROR, "conflict", many ? "More than one row looks exactly like this one, so nothing was changed." : "The row may have been changed or deleted by someone else, so it was left alone.");
        }
        if (!ok) { r->failed_at = i; return; }
        result_step(s, q, r, i);
    }
}

// ---- the connection

static void drop(Trino *t) {
    if (t->who) OPENSSL_cleanse(t->who, strlen(t->who));
    free(t->who);
    free(t->catalog);
    if (t->token) OPENSSL_cleanse(t->token, strlen(t->token));
    free(t->token);
    free(t->page);
    free(t->asks);
    free(t->schema);
    free(t->transaction);
    free(t->user);
    forget_all(&t->settings);
    forget_all(&t->roles);
    forget_all(&t->prepared);
    free(t);
}

// `Basic` with a name and a password, `Bearer` with a token, or nothing.
static bool introduce(Session *s, Trino *t, Result *r) {
    char *way = wire_setting(s->target, "options", "");
    t->browser = !strcmp(way, "browser");
    free(way);
    if (t->browser) {
        if (!t->service.address.tls && !web_here(t->service.address.host)) return service_fail(r, BQL_LOST, "", "Signing in through the browser needs an encrypted connection. Turn encryption on.");
        browser_place(&t->place, s, &t->service.address);
        t->token = browser_known(s, &t->place);
        if (t->token) bear(t, t->token); else t->who = copy_text("");
        return true;
    }
    if (!*s->password) { t->who = copy_text(""); return true; }
    if (!t->service.address.tls && !web_here(t->service.address.host)) return service_fail(r, BQL_LOST, "", "Trino takes a password or a token only over an encrypted connection. Turn encryption on.");
    char *token = wire_setting(s->target, "options", ""), *user = wire_setting(s->target, "user", "");
    bool bearer = !strcmp(token, "token"), ok = true;
    Buf b = { 0 };
    if (bearer) {
        ok = service_key(s, &t->service, "a token", r);
        bear(t, s->password);
        free(token);
        free(user);
        return ok;
    } else if (strchr(user, ':')) ok = service_fail(r, BQL_LOST, "28P01", "A user name with a colon cannot sign in with a password.");
    else {
        size_t n = strlen(user) + strlen(s->password) + 1;
        char *both = malloc(n + 1);
        if (!both) abort();
        snprintf(both, n + 1, "%s:%s", user, s->password);
        buf_room(&b, n * 2 + 40);
        buf_say(&b, "Authorization: Basic ");
        b.len += (size_t)EVP_EncodeBlock((unsigned char *)b.data + b.len, (unsigned char *)both, (int)n);
        OPENSSL_cleanse(both, n);
        free(both);
    }
    buf_say(&b, "\r\n");
    buf_add(&b, "", 1);
    t->who = b.data;
    free(token);
    free(user);
    return ok;
}

static bool trino_open(Session *s, Result *r) {
    Trino *t = calloc(1, sizeof *t);
    if (!t) abort();
    t->service = (Service){ .about = &trino_about, .web = { .wire = { .fd = -1 }, .heard = heard, .hears = t } };
    if (!service_address(s, &t->service.address, "localhost")) {
        drop(t);
        return service_fail(r, BQL_LOST, "", "The host or the port of this Trino server is not an address.");
    }
    // `catalog/schema`, as in Trino's own links.
    t->catalog = wire_setting(s->target, "dbname", "");
    char *slash = strchr(t->catalog, '/');
    t->schema = copy_text(slash ? slash + 1 : "");
    if (slash) *slash = 0;
    if (!introduce(s, t, r)) { drop(t); return false; }
    pthread_mutex_lock(&s->lock);
    s->conn = t;
    pthread_mutex_unlock(&s->lock);
    // Cheap for the server, and it says at once whether the name and the password are good.
    if (aside(s, "SELECT 1", r)) return true;
    pthread_mutex_lock(&s->lock);
    s->conn = NULL;
    pthread_mutex_unlock(&s->lock);
    service_disconnect(s, &t->service);
    drop(t);
    r->status = r->status == BQL_CANCELLED ? BQL_CANCELLED : BQL_LOST;
    return false;
}

static void trino_close(Session *s) {
    pthread_mutex_lock(&s->lock);
    Trino *t = s->conn;
    s->conn = NULL;
    pthread_mutex_unlock(&s->lock);
    if (!t) return;
    service_disconnect(s, &t->service);
    drop(t);
}

// Ends the wait of the session's own thread, which then tells the server to stop.
static void trino_cancel(Session *s) { if (s->conn) service_cancel(&((Trino *)s->conn)->service); }
static void trino_cut(Session *s) { if (s->conn) service_cut(&((Trino *)s->conn)->service); }

const Engine trino_engine = { trino_open, trino_run, trino_close, trino_cancel, trino_cut, .loader = &trino_loader, .speaks = 'r', .title = "Trino", .lasting = true };
