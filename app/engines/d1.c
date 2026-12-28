// Talks to Cloudflare D1. See `d1.h`.
#include "begin.h"
#include "load.h"
#include "d1.h"
#include "walk.h"

#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const About d1_about = { "Cloudflare D1", "Cloudflare", "Bearer", 64, "Add a LIMIT to narrow the result." };

bool d1_fail(Result *r, uint32_t status, const char *code, const char *why) { return service_fail(r, status, code, why); }

bool d1_invalid(Result *r) {
    return d1_fail(r, BQL_LOST, "", "Cloudflare D1 sent an incomplete answer. Check the connection and try again.");
}

// ---- reading an answer

enum { ROOT_SUCCESS, ROOT_RESULT, ROOT_ERRORS, ROOT_ERROR, ROOT_FIELDS };
static const char *const root_names[] = { "success", "result", "errors", "error" };
enum { ITEM_SUCCESS, ITEM_RESULTS, ITEM_ERROR, ITEM_FIELDS };
static const char *const item_names[] = { "success", "results", "error" };
enum { TABLE_COLUMNS, TABLE_ROWS, TABLE_FIELDS };
static const char *const table_names[] = { "columns", "rows" };

static bool d1_root(const Buf *reply, Json *fields) {
    Json all = { reply->data, reply->data + reply->len };
    if (!json_fields(&all, root_names, fields, ROOT_FIELDS)) return false;
    json_skip(&all);
    return all.p == all.end;
}

// What Cloudflare says about a statement that failed. The errors come first, and then an error by itself.
static bool d1_refused(Session *s, Json errors, Json error, Result *r) {
    static const char *const names[] = { "message" };
    Json said = { 0 };
    if (json_into(&errors, '[') && json_more(&errors, ']')) json_fields(&errors, names, &said, 1);
    char *why = json_string(said.p ? said : error);
    if (!why || (strlen(s->password) >= 4 && strstr(why, s->password))) {
        free(why);
        return d1_fail(r, BQL_ERROR, "", "Cloudflare D1 refused the statement. Check the SQL and what the API token may do.");
    }
    const char *conflict = strstr(why, "bql_conflict_");
    // It ends with names from inside of SQLite, and before them can stand where the mistake is.
    char *tail = strstr(why, ": SQLITE_");
    if (tail) *tail = 0;
    char *place = strstr(why, " at offset ");
    uint32_t position = 0;
    if (place && place[11 + strspn(place + 11, "0123456789")] == 0) {
        position = (uint32_t)strtoul(place + 11, NULL, 10) + 1;
        *place = 0;
    }
    if (conflict) {
        r->failed_at = (uint32_t)strtoul(conflict + 13, NULL, 10);
        d1_fail(r, BQL_ERROR, "conflict", "The number of rows changed was different, so nothing was changed. Refresh the table and try again.");
    } else if (strstr(why, "bql_rebuild_rows")) d1_fail(r, BQL_ERROR, "", "Not every row could be moved, so nothing was changed.");
    else if (strstr(why, "bql_rebuild_links")) d1_fail(r, BQL_ERROR, "", "Rows in other tables would no longer point at anything, so nothing was changed.");
    // The original speaks to people who write a worker.
    else if (strstr(why, "state.storage.transaction")) d1_fail(r, BQL_ERROR, "", "Cloudflare D1 cannot keep a transaction open. Run the statements from begin to commit together.");
    else { result_fail(r, BQL_ERROR, why); r->position = position; }
    free(why);
    return false;
}

static bool d1_beyond(const char *digits, size_t n) {
    if (n && *digits == '-') { digits++; n--; }
    return n > 16 || (n == 16 && memcmp(digits, "9007199254740991", 16) > 0);
}

// Whether rows may hold a whole number that Cloudflare rounded. Texts that look like one only cost a second question.
static bool d1_rounded(Json rows) {
    const char *p = rows.p;
    while (p && rows.end - p > 16) {
        // The 16th character ahead is no digit, so no long number begins before it.
        if (!isdigit((unsigned char)p[15])) { p += 16; continue; }
        const char *from = p + 15;
        while (from > p && isdigit((unsigned char)from[-1])) from--;
        if (from > p) { p = from; continue; }
        const char *end = p;
        while (end < rows.end && isdigit((unsigned char)*end)) end++;
        bool whole = p > rows.p && strchr("[,-", p[-1]) && end < rows.end && strchr(",]", *end);
        if (whole && d1_beyond(p, (size_t)(end - p))) return true;
        p = end;
    }
    return false;
}

// The same question once more, where whole numbers come as texts behind a mark, so none of them is rounded.
static char *d1_exactly(const char *sql, size_t n, uint32_t width) {
    Buf all = { 0 };
    char one[240];
    web_say(&all, "WITH bloodql_all(");
    for (uint32_t i = 0; i < width; i++) web_push(&all, one, (size_t)snprintf(one, sizeof one, "%sc%u", i ? "," : "", i));
    web_say(&all, ") AS (");
    web_push(&all, sql, n);
    web_say(&all, "\n) SELECT ");
    // A text that begins with the mark gets another one before it.
    for (uint32_t i = 0; i < width; i++) web_push(&all, one, (size_t)snprintf(one, sizeof one,
        "%sCASE WHEN typeof(c%u)='integer' OR (typeof(c%u)='text' AND substr(c%u,1,1)=char(1)) THEN char(1)||c%u ELSE c%u END", i ? "," : "", i, i, i, i, i));
    web_say(&all, " FROM bloodql_all");
    return all.data;
}

// 1 = integer, 2 = real, 4 = text, 8 = blob. A column with one kind of value in it says so, unless a declared type is known.
static const char *d1_type(uint8_t holds) { return holds == 8 ? "blob" : holds == 1 ? "integer" : holds && holds < 4 ? "real" : ""; }

static void d1_typed(Result *r, uint32_t i, uint8_t holds) {
    free(r->types[i]);
    r->types[i] = copy_text(d1_type(holds));
}

// How whole numbers come. Most are as they are, some stand behind a mark, and some were rounded with no way to ask again.
enum { AS_SENT, AS_MARKED, AS_ROUNDED };

static bool d1_rows(Json names, Json rows, int how, Result *r, uint64_t limit) {
    uint32_t width = 0;
    Json rest = names;
    if (!json_into(&rest, '[') || !json_into(&rows, '[')) return d1_invalid(r);
    while (json_more(&rest, ']') && json_next(&rest).p) width++;
    result_columns(r, width);
    json_into(&names, '[');
    for (uint32_t i = 0; i < width; i++) {
        json_skip(&names);
        r->names[i] = json_string(json_next(&names));
        if (!r->names[i]) return d1_invalid(r);
        r->types[i] = copy_text("");
    }
    uint8_t *holds = calloc(width + 1, 1);
    if (!holds) abort();
    Buf plain = { 0 };
    bool good = true;
    while (good && json_more(&rows, ']')) {
        if ((limit && r->rows >= limit) || r->truncated) { r->truncated = true; break; }
        good = width && json_into(&rows, '[');
        for (uint32_t i = 0; good && i < width; i++) {
            Json value = { 0 };
            good = json_more(&rows, ']') && (value = json_next(&rows)).p;
            if (!good) break;
            const char *p = value.p;
            size_t n = (size_t)(value.end - value.p);
            uint8_t is = 0;
            if (*p == '"') {
                is = 4;
                p++; n -= 2;
                if (memchr(p, '\\', n)) { plain.len = 0; json_plain(&plain, p, n); p = plain.data ? plain.data : ""; n = plain.len; }
                if (how == AS_MARKED && n && *p == 1) { p++; n--; if (n && *p != 1) is = 1; }
            } else if (*p == '[') {
                is = 8;
                plain.len = 0;
                web_say(&plain, "x'");
                Json bytes = value;
                json_into(&bytes, '[');
                while (good && json_more(&bytes, ']')) {
                    Json byte = json_next(&bytes);
                    char *end = NULL, hex[2];
                    unsigned long x = byte.p ? strtoul(byte.p, &end, 10) : 256;
                    good = x <= 255 && end == byte.end;
                    hex_of(hex, &(uint8_t){ (uint8_t)x }, 1);
                    web_push(&plain, hex, 2);
                }
                web_say(&plain, "'");
                p = plain.data; n = plain.len;
            } else if (*p == 't' || *p == 'f') { is = 1; p = *p == 't' ? "1" : "0"; n = 1; }
            else if (*p == '{') good = false;
            else if (*p != 'n') is = memchr(p, '.', n) || memchr(p, 'e', n) || memchr(p, 'E', n) ? 2 : 1;
            if (how == AS_ROUNDED && is == 1 && d1_beyond(p, n)) {
                is = 4;
                plain.len = 0;
                web_say(&plain, "≈ ");
                web_push(&plain, p, n);
                p = plain.data; n = plain.len;
            }
            holds[i] |= is;
            // A file is written while it comes, so what its first row holds decides.
            if (r->flow && !r->rows && is && is != 4) d1_typed(r, i, is);
            r->raw = is == 8 || (r->flow && is && is != 4);
            if (good) result_value(r, p, n, !is);
        }
        good = good && !json_more(&rows, ']');
    }
    for (uint32_t i = 0; i < width && !r->flow; i++) d1_typed(r, i, holds[i]);
    free(plain.data);
    free(holds);
    return good ? r->status == BQL_OK : d1_invalid(r);
}

// ---- sending a request

void d1_hold(Session *s, bool on) { if (s->conn) service_hold(s, s->conn, on); }

// Whether the answer is one about SQL, with its problems in it. Everything else is told in our words.
static bool d1_answered(Session *s, D1 *c, const Buf *reply, Result *r) {
    int code = c->service.web.code;
    if (code == 401 || code == 403) return d1_fail(r, BQL_LOST, "28P01", "Cloudflare D1 refused the API token. Check its permissions.");
    if (code == 404) return d1_fail(r, BQL_LOST, "", "Cloudflare D1 cannot find this database. Check the account ID and database ID.");
    if (code == 413) return d1_fail(r, BQL_ERROR, "", "This is too much at once for Cloudflare D1. Split it into smaller parts.");
    if (code == 429) return d1_fail(r, BQL_LOST, "", "Cloudflare D1 is busy. Try again later.");
    if (code < 400 && !c->service.web.broken) return true;
    Json root[ROOT_FIELDS];
    if (!c->service.web.broken && d1_root(reply, root) && (json_kind(root[ROOT_ERRORS]) == '[' || root[ROOT_ERROR].p)) return d1_refused(s, root[ROOT_ERRORS], root[ROOT_ERROR], r);
    if (code >= 500) return d1_fail(r, BQL_LOST, "", "Cloudflare D1 is busy. Try again later.");
    if (code < 400) return d1_invalid(r);
    char why[120];
    snprintf(why, sizeof why, "Cloudflare D1 answered HTTP %d. Check the host and connection settings.", code);
    return d1_fail(r, BQL_ERROR, "", why);
}

bool d1_post(Session *s, D1Batch *b, bool read, bool force, Buf *reply, Result *r) {
    D1 *c = s->conn;
    web_say(&b->body, "]}");
    return service_ask(s, &c->service, "", b->body.data, read, force, reply, r) && d1_answered(s, c, reply, r);
}

// ---- batches

static const char d1_opening[] = "{\"batch\":[";

static void d1_begin_item(D1Batch *b, char asks) {
    web_say(&b->body, b->count++ ? "," : d1_opening);
    web_push(&b->asks, &asks, 1);
}

bool d1_add(D1Batch *b, const Statement *st, uint32_t at, bool read, Result *r) {
    Buf sql = { 0 };
    D1Looks looks;
    if (!d1_sql(st, read, &sql, &looks, r)) { free(sql.data); return false; }
    d1_begin_item(b, 0);
    web_say(&b->body, "{\"sql\":");
    json_text(&b->body, sql.data, sql.len);
    web_say(&b->body, ",\"params\":[");
    for (uint32_t i = 0; i < st->params; i++) {
        const char *v = st->values[i];
        if (i) web_say(&b->body, ",");
        if (!v) web_say(&b->body, "null");
        else if (looks.numbers[i]) d1_number(&b->body, v, strlen(v));
        else json_text(&b->body, v, strlen(v));
    }
    web_say(&b->body, "]}");
    free(sql.data);
    if (!looks.changes) return true;
    char ask[200];
    if (st->expected < 0) snprintf(ask, sizeof ask, "{\"sql\":\"SELECT changes()\"}");
    // Looking at the number later would be too late, so the wrong one is a mistake that takes everything back.
    else snprintf(ask, sizeof ask, "{\"sql\":\"SELECT CASE WHEN changes() <> %lld THEN json_extract('{}', 'bql_conflict_%u') ELSE changes() END\"}", (long long)st->expected, at);
    d1_begin_item(b, 1);
    web_say(&b->body, ask);
    return true;
}

bool d1_add_sql(D1Batch *b, const char *sql, Result *r) { return d1_add(b, &(Statement){ .sql = sql, .expected = -1 }, 0, false, r); }

void d1_join(D1Batch *b, const D1Batch *more) {
    if (!more->count) return;
    web_say(&b->body, b->count ? "," : d1_opening);
    web_push(&b->body, more->body.data + sizeof d1_opening - 1, more->body.len - (sizeof d1_opening - 1));
    web_push(&b->asks, more->asks.data, more->asks.len);
    b->count += more->count;
}

void d1_drop(D1Batch *b) {
    free(b->body.data);
    free(b->asks.data);
    *b = (D1Batch){ 0 };
}

static uint64_t d1_count_of(Json table) {
    Json parts[TABLE_FIELDS];
    if (!json_fields(&table, table_names, parts, TABLE_FIELDS)) return 0;
    Json rows = parts[TABLE_ROWS];
    return json_into(&rows, '[') && json_into(&rows, '[') && json_more(&rows, ']') ? strtoull(rows.p, NULL, 10) : 0;
}

// The rows of one statement. When Cloudflare rounded a number in them, the same question is asked again without that.
static bool d1_table(Session *s, const Statement *st, Json table, Result *r, uint64_t limit) {
    Json parts[TABLE_FIELDS];
    if (!json_fields(&table, table_names, parts, TABLE_FIELDS)) return d1_invalid(r);
    if (!d1_rounded(parts[TABLE_ROWS])) return d1_rows(parts[TABLE_COLUMNS], parts[TABLE_ROWS], AS_SENT, r, limit);
    uint32_t width = 0;
    Json names = parts[TABLE_COLUMNS];
    for (json_into(&names, '['); json_more(&names, ']') && json_next(&names).p;) width++;
    Buf sql = { 0 }, reply = { 0 };
    D1Looks looks;
    D1Batch b = { 0 };
    bool ok = d1_sql(st, false, &sql, &looks, r);
    char *exact = ok && looks.query ? d1_exactly(st->sql, d1_length(st->sql), width) : NULL;
    free(sql.data);
    // What changed something cannot be asked again, and a very long question has no room for more.
    if (!exact || strlen(exact) > D1_SQL) {
        free(exact);
        return ok && d1_rows(parts[TABLE_COLUMNS], parts[TABLE_ROWS], AS_ROUNDED, r, limit);
    }
    Statement again = *st;
    again.sql = exact;
    Json root[ROOT_FIELDS], item[ITEM_FIELDS], second[TABLE_FIELDS];
    ok = d1_add(&b, &again, 0, true, r) && d1_post(s, &b, true, false, &reply, r);
    if (ok) {
        ok = d1_root(&reply, root) && json_into(&root[ROOT_RESULT], '[') && json_fields(&root[ROOT_RESULT], item_names, item, ITEM_FIELDS)
            && json_fields(&item[ITEM_RESULTS], table_names, second, TABLE_FIELDS);
        ok = ok ? d1_rows(parts[TABLE_COLUMNS], second[TABLE_ROWS], AS_MARKED, r, limit) : d1_invalid(r);
    }
    free(exact); free(reply.data);
    d1_drop(&b);
    return ok;
}

static bool d1_answers(Session *s, const D1Batch *b, Request *q, uint32_t at, const Buf *reply, Result *r) {
    Json root[ROOT_FIELDS], item[ITEM_FIELDS], none = { 0 };
    if (!d1_root(reply, root)) return d1_invalid(r);
    if (json_kind(root[ROOT_SUCCESS]) != 't') return d1_refused(s, root[ROOT_ERRORS], root[ROOT_ERROR], r);
    Json *items = &root[ROOT_RESULT];
    if (!json_into(items, '[')) return d1_invalid(r);
    uint64_t changed = 0;
    for (uint32_t i = 0; i < b->count; i++) {
        if (q) r->failed_at = at;
        if (!json_more(items, ']') || !json_fields(items, item_names, item, ITEM_FIELDS)) return d1_invalid(r);
        if (json_kind(item[ITEM_SUCCESS]) != 't') return d1_refused(s, none, item[ITEM_ERROR], r);
        Json table = item[ITEM_RESULTS];
        bool asked = i + 1 < b->count && b->asks.data[i + 1];
        uint64_t changes = 0;
        if (asked) {
            i++;
            if (!json_more(items, ']') || !json_fields(items, item_names, item, ITEM_FIELDS)) return d1_invalid(r);
            changes = d1_count_of(item[ITEM_RESULTS]);
        }
        if (asked) changed = changes;
        if (!q) continue;
        if (!d1_table(s, &q->list[at], table, r, q->max_rows)) return false;
        r->affected = asked ? changes : r->rows;
        result_step(s, q, r, at++);
    }
    if (!q) r->affected = changed;
    return true;
}

bool d1_send(Session *s, D1Batch *b, Request *q, uint32_t from, bool force, Result *r) {
    Buf reply = { 0 };
    bool ok = d1_post(s, b, q && (q->flags & BQL_READ_ONLY), force, &reply, r) && d1_answers(s, b, q, from, &reply, r);
    free(reply.data);
    return ok;
}

bool d1_ask(Session *s, const Statement *st, Result *r) {
    Request q = { .flags = BQL_READ_ONLY, .statements = 1, .list = (Statement *)st };
    D1Batch b = { 0 };
    bool ok = d1_add(&b, st, 0, true, r) && d1_send(s, &b, &q, 0, false, r);
    d1_drop(&b);
    return ok;
}

// ---- the engine

static void d1_close(Session *s) {
    pthread_mutex_lock(&s->lock);
    D1 *c = s->conn;
    s->conn = NULL;
    pthread_mutex_unlock(&s->lock);
    if (!c) return;
    wire_close(&c->service.web.wire);
    sqlite3_free((void *)c->service.address.path);
    free(c->kept.data);
    free(c);
}

static void d1_cancel(Session *s) { if (s->conn) service_cancel(s->conn); }
static void d1_cut(Session *s) { if (s->conn) service_cut(s->conn); }

static bool d1_id(const char *id) { return *id && !id[strspn(id, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")]; }

static bool d1_address(Session *s, Address *a) {
    char *account = wire_setting(s->target, "user", ""), *database = wire_setting(s->target, "dbname", "");
    bool ok = d1_id(account) && d1_id(database) && service_address(s, a, "api.cloudflare.com");
    if (ok) {
        a->path = sqlite3_mprintf("/client/v4/accounts/%s/d1/database/%s/raw", account, database);
        if (!a->path) abort();
        a->path_len = strlen(a->path);
    }
    free(account); free(database);
    return ok;
}

static bool d1_open(Session *s, Result *r) {
    D1 *c = calloc(1, sizeof *c);
    if (!c) abort();
    c->service.about = &d1_about;
    c->service.web.wire.fd = -1;
    if (!service_key(s, &c->service, "an API token", r)) { free(c); return false; }
    if (!d1_address(s, &c->service.address)) { free(c); return d1_fail(r, BQL_ERROR, "", "Check the Cloudflare D1 host, port, account ID and database ID."); }
    pthread_mutex_lock(&s->lock);
    s->conn = c;
    pthread_mutex_unlock(&s->lock);
    // The first question tells whether the token is good, and asking for that alone would take as long again. Only a
    // token that a command gave has to be tried now, since the command can still be asked for a new one.
    bool ok = service_reach(s, &c->service, false, r);
    if (ok && (s->asks || s->start)) {
        Result *probe = result_new();
        ok = d1_ask(s, &(Statement){ .sql = "SELECT 1", .expected = -1 }, probe) || d1_fail(r, probe->status, probe->code, probe->error);
        result_drop(probe);
    }
    if (!ok) d1_close(s);
    return ok;
}

static bool d1_reads(const Request *q) {
    return q->ticket && q->statements == 1 && (q->flags & BQL_READ_ONLY) && !(q->flags & (BQL_HAND | BQL_TRIAL | BQL_HEAR)) && !q->flow && !q->load && !q->backup;
}

static void d1_forget(D1 *c) {
    free(c->kept.data);
    c->kept = (Buf){ 0 };
    memset(c->kept_for, 0, sizeof c->kept_for);
}

static bool d1_kept(Session *s, uint32_t at, Request *q, Result *r) {
    D1 *c = s->conn;
    Json root[ROOT_FIELDS], item[ITEM_FIELDS];
    if (!d1_root(&c->kept, root) || !json_into(&root[ROOT_RESULT], '[')) return d1_invalid(r);
    for (uint32_t i = 0; i < at; i++) if (!json_more(&root[ROOT_RESULT], ']') || !json_next(&root[ROOT_RESULT]).p) return d1_invalid(r);
    if (!json_more(&root[ROOT_RESULT], ']') || !json_fields(&root[ROOT_RESULT], item_names, item, ITEM_FIELDS)) return d1_invalid(r);
    if (!d1_table(s, &q->list[0], item[ITEM_RESULTS], r, q->max_rows)) return false;
    r->affected = r->rows;
    return true;
}

// The journey takes far longer than the answer. So when the app looks something up, what waits behind it goes along if it
// only reads too, and its answer is kept until its turn comes. False when nothing went along, or when one of them was
// refused, which refuses all. Then each goes alone.
static bool d1_along(Session *s, Request *q, Result *r, bool *ok) {
    D1 *c = s->conn;
    D1Batch b = { 0 };
    uint64_t tickets[D1_ALONG + 1] = { q->ticket };
    if (!d1_add(&b, &q->list[0], 0, true, r)) { d1_drop(&b); return !(*ok = false); }
    // Whoever asks several things at once needs a moment for the next one. It is over when nothing came in a thousandth
    // of a second.
    for (uint32_t many = 0, was = 0; many < D1_ALONG; was = many) {
        nanosleep(&(struct timespec){ .tv_nsec = 1000000 }, NULL);
        many = 0;
        pthread_mutex_lock(&s->lock);
        for (Request *next = s->first; next && many < D1_ALONG && d1_reads(next); next = next->next) many++;
        pthread_mutex_unlock(&s->lock);
        if (many == was) break;
    }
    pthread_mutex_lock(&s->lock);
    for (Request *next = s->first; next && b.count <= D1_ALONG && d1_reads(next); next = next->next) {
        D1Batch one = { 0 };
        Result *why = result_new();
        bool fits = d1_add(&one, &next->list[0], 0, true, why);
        if (fits) { tickets[b.count] = next->ticket; d1_join(&b, &one); }
        d1_drop(&one);
        result_drop(why);
        if (!fits) break;
    }
    pthread_mutex_unlock(&s->lock);
    Buf reply = { 0 };
    Json root[ROOT_FIELDS];
    bool went = b.count > 1;
    if (went) {
        *ok = d1_post(s, &b, true, false, &reply, r);
        // Without a connection there is no use in trying again. Everything else may be the fault of what went along.
        if (!*ok) went = r->status != BQL_ERROR || service_stopped(s);
        else if ((went = d1_root(&reply, root) && json_kind(root[ROOT_SUCCESS]) == 't')) {
            c->kept = reply;
            reply = (Buf){ 0 };
            memcpy(c->kept_for, tickets, sizeof tickets);
            *ok = d1_kept(s, 0, q, r);
        }
    }
    free(reply.data);
    d1_drop(&b);
    return went;
}

static bool d1_each(Session *s, Request *q, Result *r) {
    bool read = q->flags & BQL_READ_ONLY, ok = true;
    for (uint32_t i = 0; ok && i < q->statements; i++) {
        D1Batch b = { 0 };
        r->failed_at = i;
        ok = d1_add(&b, &q->list[i], i, read, r) && d1_send(s, &b, q, i, false, r);
        d1_drop(&b);
    }
    return ok;
}

static bool d1_look(Session *s, Request *q, Result *r) {
    D1 *c = s->conn;
    for (uint32_t i = 1; c->kept.data && i <= D1_ALONG; i++) if (c->kept_for[i] == q->ticket) return d1_kept(s, i, q, r);
    d1_forget(c);
    bool ok = false;
    if (q->flags & BQL_OURS && d1_along(s, q, r, &ok)) return ok;
    result_forget(r);
    return d1_each(s, q, r);
}

static bool d1_whole(Session *s, Request *q, Result *r) {
    bool read = q->flags & BQL_READ_ONLY, ok = true;
    D1Batch b = { 0 };
    for (uint32_t i = 0; ok && i < q->statements; i++) {
        r->failed_at = i;
        ok = d1_add(&b, &q->list[i], i, read, r);
    }
    if (ok) {
        r->failed_at = 0;
        ok = d1_send(s, &b, q, 0, false, r);
    }
    d1_drop(&b);
    return ok;
}

static void d1_run(Session *s, Request *q, Result *r) {
    if (q->flags & BQL_HAND) {
        d1_fail(r, BQL_ERROR, "", "Cloudflare D1 cannot keep a transaction open. Turn off Commit by hand, or run the statements from begin to commit together.");
        return;
    }
    if (d1_reads(q)) {
        d1_look(s, q, r);
        if (r->status == BQL_LOST || service_stopped(s)) d1_close(s);
        return;
    }
    d1_forget(s->conn);
    bool read = q->flags & BQL_READ_ONLY;
    bool ok = !read && (q->flags & BQL_REBUILD) ? d1_rebuild(s, q, r)
        : !read && (q->flags & BQL_ALL_OR_NOTHING) ? d1_whole(s, q, r) : d1_each(s, q, r);
    if (ok) r->failed_at = 0;
    if (r->status == BQL_LOST || service_stopped(s)) d1_close(s);
}

const Engine d1_engine = { d1_open, d1_run, d1_close, d1_cancel, d1_cut, .loader = &d1_loader, .speaks = 's', .title = "Cloudflare D1", .lasting = true };
