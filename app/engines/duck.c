// DuckDB files. See `duck_file.c` for who has a file open, and `duck_values.c` for how its values are read.
#include "duck.h"
#include "load.h"
#include "reading.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

static bool duck_open(Session *s, Result *r) {
    if (s->ssh && *s->ssh) { result_fail(r, BQL_ERROR, "DuckDB opens files on this computer only. Copy the file here, or mount its folder."); return false; }
    if (!duck_library(r)) return false;
    Duck *d = duck_join(s);
    if (!duck_begin(d, s->agent ? DUCK_GUARDED : DUCK_READS, r)) { duck_leave(d); return false; }
    duck_done(d);
    pthread_mutex_lock(&s->lock);
    s->conn = d;
    pthread_mutex_unlock(&s->lock);
    return true;
}

static void duck_close(Session *s) {
    pthread_mutex_lock(&s->lock);
    Duck *d = s->conn;
    s->conn = NULL;
    pthread_mutex_unlock(&s->lock);
    if (d) duck_leave(d);
}

static void duck_cancel(Session *s) { if (s->conn) duck_stop(s->conn); }

// ---- mistakes

// "Binder Error: words\n\nLINE 1: select nme from t\n               ^". The kind is its code, and the sign below says where it is.
void duck_failure(Result *r, const char *why, const char *sql) {
    if (!why || !*why) why = "DuckDB gave no reason.";
    const char *line = strstr(why, "\n\nLINE "), *kind = strstr(why, " Error: "), *end = line ? line : why + strlen(why);
    bool known = kind && kind < end && kind - why < 40;
    const char *from = known ? kind + strlen(" Error: ") : why;
    while (end > from && (end[-1] == '\n' || end[-1] == ' ')) end--;
    char *said = copy_bytes((const uint8_t *)from, (size_t)(end - from));
    // "... because key "customer_id: 1" is still referenced by a foreign key in a different table. If this is ..."
    const char *held = strstr(said, " is still referenced by a foreign key"), *key = held ? strstr(said, "because key \"") : NULL;
    char *more = strstr(said, " If this is an unexpected constraint violation");
    if (key && key < held) {
        char text[600];
        key += strlen("because key \"");
        snprintf(text, sizeof text, "Other rows still link to this one, through %.*s. Until they are gone DuckDB keeps it from being deleted, and also its lists, structs and indexed columns from being changed.", (int)(held - key - 1 < 300 ? held - key - 1 : 300), key);
        result_fail(r, BQL_ERROR, text);
    } else {
        if (more) *more = 0;
        result_fail(r, BQL_ERROR, said);
    }
    free(said);
    if (known) { free(r->code); r->code = copy_bytes((const uint8_t *)why, (size_t)(kind - why)); }
    if (strstr(why, "in read-only mode")) { free(r->code); r->code = copy_text("reading"); }
    if (!line || !sql) return;
    // The number of the line, its text, and how far the sign stands from its start.
    char *after = NULL;
    long number = strtol(line + 7, &after, 10);
    const char *text = after && *after == ':' ? after + 2 : NULL, *below = text ? strchr(text, '\n') : NULL;
    if (!below) return;
    size_t before = (size_t)(text - line - 2), sign = strspn(below + 1, " "), width = (size_t)(below - text);
    if (below[1 + sign] != '^' || sign < before) return;
    sign -= before;
    const char *at = sql;
    for (long i = 1; i < number && at; i++) { at = strchr(at, '\n'); if (at) at++; }
    if (!at) return;
    // A long line is cut on both sides, so what is left of it has to be found again.
    if (width > 3 && !strncmp(text, "...", 3) && sign >= 3) {
        size_t rest = width - 3;
        if (rest > 3 && !strncmp(text + width - 3, "...", 3)) rest -= 3;
        char *part = copy_bytes((const uint8_t *)text + 3, rest);
        const char *found = strstr(at, part);
        free(part);
        if (!found) return;
        at = found;
        sign -= 3;
    }
    if (sign <= strlen(at)) r->position = (uint32_t)(at - sql + (long)sign) + 1;
}

static void refuse(Result *r, const char *why) {
    result_fail(r, BQL_ERROR, why);
    free(r->code);
    r->code = copy_text("reading");
}

static bool quiet(Duck *d, const char *sql, Result *r) {
    DuckResult said;
    bool ok = !duckdb_query(d->con, sql, &said);
    if (!ok && r) duck_failure(r, duckdb_result_error(&said), NULL);
    duckdb_destroy_result(&said);
    return ok;
}

// ---- what may run while only reading is allowed

static const char ONLY[] = "Only reading is allowed here, and this can change something or reach files, programs or other servers.";

static const char *word(const char **at, size_t *n) {
    const char *from = over_space(*at, 'd'), *p = from;
    while (inner(*p)) p++;
    *n = (size_t)(p - from);
    *at = p;
    return from;
}

static bool is_word(const char *from, size_t n, const char *what) { return n == strlen(what) && !strncasecmp(from, what, n); }

// A transaction that only reads still writes files, with COPY for one, and EXPLAIN ANALYZE runs what stands behind it. So only
// statements that ask for rows get in, whatever they are wrapped in.
static const char *refuses(Duck *d, const char *sql, int kind) {
    static const char *const tells[] = { "table_info", "show_tables", "show_tables_expanded", "show_databases", "database_list", "database_size", "storage_info",
        "collations", "functions", "version", "platform", "metadata_info", "show", "extension_versions", NULL };
    static const char *const asks[] = { "pivot", "unpivot", "from", "with", "select", NULL };
    const char *p = sql, *from;
    size_t n;
    switch (kind) {
        case DUCK_SELECT: return NULL;
        case DUCK_MULTI:
            while (*(p = over_space(p, 'd')) == '(') p++;
            from = word(&p, &n);
            return named(from, n, asks) ? NULL : ONLY;
        case DUCK_PRAGMA: case DUCK_CALL: {
            from = word(&p, &n);
            bool call = is_word(from, n, "call");
            from = word(&p, &n);
            if (call) return (n > 7 && !strncasecmp(from, "pragma_", 7) && named(from + 7, n - 7, tells)) || (n > 7 && !strncasecmp(from, "duckdb_", 7)) ? NULL : ONLY;
            return *over_space(p, 'd') != '=' && named(from, n, tells) ? NULL : ONLY;
        }
        case DUCK_EXPLAIN: {
            bool runs = false;
            word(&p, &n);
            const char *then = p;
            from = word(&then, &n);
            if (is_word(from, n, "analyze")) { runs = true; p = then; }
            if (*over_space(p, 'd') == '(') {
                // `(analyze, format json)`. With a query in brackets instead, this finds no option and asks about all of it.
                const char *open = over_space(p, 'd') + 1, *name = open;
                from = word(&name, &n);
                if (is_word(from, n, "analyze") || is_word(from, n, "format")) {
                    const char *close = strchr(open, ')');
                    if (!close) return ONLY;
                    for (const char *q = open; q < close; q++) if (!strncasecmp(q, "analyze", 7)) runs = true;
                    p = close + 1;
                }
            }
            if (!runs) return NULL;
            void *inside = NULL;
            const char *no = duckdb_prepare(d->con, p, &inside) ? ONLY : refuses(d, p, duckdb_prepared_statement_type(inside));
            duckdb_destroy_prepare(&inside);
            return no;
        }
        default: return ONLY;
    }
}

// Whether a statement leaves something in the connection that would go away with it.
static bool leaves(const char *sql, int kind) {
    static const char *const temporary[] = { "temp", "temporary", NULL };
    if (kind == DUCK_SET || kind == DUCK_PREPARE || kind == DUCK_LOAD || kind == DUCK_ATTACH || kind == DUCK_PRAGMA) return true;
    if (kind != DUCK_CREATE) return false;
    // Our own, for the rows of a table that is written again, is gone when its transaction is.
    if (!strncmp(sql, "create temp table \"bloodql keeps ", 33)) return false;
    size_t n;
    const char *p = sql, *from = word(&p, &n);
    from = word(&p, &n);
    if (is_word(from, n, "or")) { word(&p, &n); from = word(&p, &n); }
    return named(from, n, temporary);
}

// ---- one statement

static bool bind(void *statement, const Statement *st, Result *r) {
    for (uint32_t i = 0; i < st->params; i++) {
        const char *v = st->values[i];
        if (v ? duckdb_bind_varchar_length(statement, i + 1, v, st->sizes ? st->sizes[i] : strlen(v)) : duckdb_bind_null(statement, i + 1)) {
            result_fail(r, BQL_ERROR, "The statement does not take as many values as it was given.");
            return false;
        }
    }
    return true;
}

static void in_quotes(Buf *out, const char *name) {
    buf_say(out, "\"");
    for (const char *p = name; *p; p++) { if (*p == '"') buf_say(out, "\""); buf_add(out, p, 1); }
    buf_say(out, "\"");
}

// A few types only DuckDB can write as text. When an answer has one, the same query runs with those columns made a text.
static void *with_texts(Duck *d, void *statement, const char *sql, Shape **types, uint64_t *count) {
    if (!duckdb_prepared_statement_column_count || !duckdb_prepared_statement_column_logical_type || !duckdb_prepared_statement_column_name) return statement;
    uint64_t n = duckdb_prepared_statement_column_count(statement);
    Shape *all = calloc(n + 1, sizeof *all);
    if (!all) abort();
    bool any = false;
    for (uint64_t i = 0; i < n; i++) { shape_of(&all[i], duckdb_prepared_statement_column_logical_type(statement, i)); any |= shape_foreign(&all[i]); }
    void *other = NULL;
    if (any) {
        Buf out = { 0 };
        char c[32];
        size_t len = strlen(sql);
        while (len && strchr("; \t\r\n", sql[len - 1])) len--;
        buf_say(&out, "SELECT ");
        for (uint64_t i = 0; i < n; i++) {
            snprintf(c, sizeof c, "%sc%llu%s AS ", i ? ", " : "", (unsigned long long)i, shape_foreign(&all[i]) ? "::VARCHAR" : "");
            buf_say(&out, c);
            in_quotes(&out, duckdb_prepared_statement_column_name(statement, i));
        }
        buf_say(&out, " FROM (");
        buf_add(&out, sql, len);
        buf_say(&out, "\n) AS bloodql(");
        for (uint64_t i = 0; i < n; i++) { snprintf(c, sizeof c, "%sc%llu", i ? ", " : "", (unsigned long long)i); buf_say(&out, c); }
        buf_say(&out, ")");
        buf_add(&out, "", 1);
        if (duckdb_prepare(d->con, out.data, &other)) duckdb_destroy_prepare(&other);
        free(out.data);
    }
    if (other) { duckdb_destroy_prepare(&statement); *types = all; *count = n; return other; }
    for (uint64_t i = 0; i < n; i++) shape_free(&all[i]);
    free(all);
    return statement;
}

// Whether times with a zone are shown in the zone of this computer. In any other one they are shown as UTC, which is right too.
static bool zone_is_ours(Duck *d) {
    DuckResult said;
    bool same = false;
    if (!duckdb_query(d->con, "SELECT current_setting('TimeZone')", &said)) {
        void *chunk = duckdb_fetch_chunk(said);
        if (chunk && duckdb_data_chunk_get_size(chunk)) {
            const DuckText *t = duckdb_vector_get_data(duckdb_data_chunk_get_vector(chunk, 0));
            uint32_t n = t->small.length;
            char zone[128], path[256] = "", *name;
            snprintf(zone, sizeof zone, "%.*s", (int)(n < 100 ? n : 100), n <= 12 ? t->small.inlined : t->large.at);
            const char *set = getenv("TZ");
            if (set && *set) snprintf(path, sizeof path, "%s", set);
            else if (realpath("/etc/localtime", path) == NULL) *path = 0;
            name = strstr(path, "zoneinfo/");
            same = !strcmp(name ? name + 9 : path, zone);
        }
        if (chunk) duckdb_destroy_data_chunk(&chunk);
    }
    duckdb_destroy_result(&said);
    return same;
}

static bool zoned(const Shape *s) {
    if (s->id == DUCK_TIMESTAMP_TZ || s->id == DUCK_TIMESTAMP_TZ_NS) return true;
    uint32_t n = s->id == DUCK_LIST || s->id == DUCK_ARRAY ? 1 : s->id == DUCK_MAP ? 2 : s->id == DUCK_ENUM ? 0 : s->count;
    for (uint32_t i = 0; i < n; i++) if (zoned(&s->parts[i])) return true;
    return false;
}

// Reads the rows of an answer, as many as are wanted.
static bool rows(Duck *d, Request *q, const char *sql, DuckResult *result, const Shape *meant, uint64_t known, Result *r) {
    uint64_t columns = duckdb_column_count(result);
    result_columns(r, (uint32_t)columns);
    Shape *shapes = calloc(columns + 1, sizeof *shapes);
    if (!shapes) abort();
    Buf text = { 0 };
    bool here = false, ok = true, any = false;
    for (uint64_t i = 0; i < columns; i++) {
        shape_of(&shapes[i], duckdb_column_logical_type(result, i));
        text.len = 0;
        shape_name(meant && i < known ? &meant[i] : &shapes[i], &text);
        buf_add(&text, "", 1);
        r->names[i] = copy_text(duckdb_column_name(result, i));
        r->types[i] = copy_text(text.data);
        any |= zoned(&shapes[i]);
    }
    if (any) here = zone_is_ours(d);
    for (bool over = false; !over;) {
        void *chunk = duckdb_fetch_chunk(*result);
        if (!chunk) {
            const char *why = duckdb_result_error(result);
            if (why && *why) { duck_failure(r, why, sql); ok = false; }
            break;
        }
        uint64_t size = duckdb_data_chunk_get_size(chunk);
        for (uint64_t i = 0; size && i < columns; i++) shape_look(&shapes[i], duckdb_data_chunk_get_vector(chunk, i));
        for (uint64_t y = 0; y < size; y++) {
            if ((q->max_rows && r->rows >= q->max_rows) || r->truncated) { r->truncated = over = true; break; }
            for (uint64_t i = 0; i < columns; i++) {
                const Shape *one = &shapes[i];
                if (shape_null(one, y)) { result_value(r, "", 0, true); continue; }
                text.len = 0;
                shape_text(one, y, here, &text);
                r->raw = one->id == DUCK_BLOB || (r->flow && shape_number(one));
                result_value(r, text.data ? text.data : "", text.len, false);
            }
        }
        duckdb_destroy_data_chunk(&chunk);
    }
    for (uint64_t i = 0; i < columns; i++) shape_free(&shapes[i]);
    free(shapes);
    free(text.data);
    return ok;
}

bool duck_one(Session *s, Request *q, const Statement *st, Result *r) {
    Duck *d = s->conn;
    bool read = (q->flags & BQL_READ_ONLY) != 0;
    void *extracted = NULL, *statement = NULL;
    uint64_t many = duckdb_extract_statements(d->con, st->sql, &extracted);
    if (many != 1) {
        const char *why = many ? NULL : duckdb_extract_statements_error(extracted);
        // Nothing but a comment is nothing to do.
        bool nothing = !many && (!why || !*why);
        if (many) result_fail(r, BQL_ERROR, "Only one statement can run here.");
        else if (!nothing) duck_failure(r, why, st->sql);
        duckdb_destroy_extracted(&extracted);
        return nothing;
    }
    // What a text hides is looked for before DuckDB sees it, since it already reads files while it prepares a statement.
    const char *no = read ? reaches_out(st->sql, 'd', false, false, s->agent) : NULL;
    bool ok = !no;
    if (no) refuse(r, no);
    if (ok && duckdb_prepare_extracted_statement(d->con, extracted, 0, &statement)) { duck_failure(r, duckdb_prepare_error(statement), st->sql); ok = false; }
    duckdb_destroy_extracted(&extracted);
    int kind = ok ? duckdb_prepared_statement_type(statement) : 0;
    if (ok && read && (no = refuses(d, st->sql, kind))) { refuse(r, no); ok = false; }
    Shape *types = NULL;
    uint64_t count = 0;
    if (ok && kind == DUCK_SELECT) statement = with_texts(d, statement, st->sql, &types, &count);
    DuckResult result = { 0 };
    bool ran = false;
    ok = ok && bind(statement, st, r);
    if (ok) {
        // An answer can be larger than the memory, so it comes piece by piece where only so many rows are wanted.
        bool flows = kind == DUCK_SELECT && duckdb_execute_prepared_streaming;
        ran = true;
        ok = !(flows ? duckdb_execute_prepared_streaming : duckdb_execute_prepared)(statement, &result);
        if (!ok) duck_failure(r, duckdb_result_error(&result), st->sql);
    }
    // 3 says that it answers with rows, and 1 that it changed some.
    int gives = ok ? duckdb_result_return_type(result) : 0;
    if (gives == 3 && duckdb_column_count(&result)) { ok = rows(d, q, st->sql, &result, types, count, r); r->affected = r->rows; }
    else if (gives == 1) r->affected = duckdb_rows_changed(&result);
    if (ran) duckdb_destroy_result(&result);
    duckdb_destroy_prepare(&statement);
    for (uint64_t i = 0; i < count; i++) shape_free(&types[i]);
    free(types);
    if (ok && kind == DUCK_TRANSACTION) {
        const char *p = st->sql;
        size_t n;
        const char *from = word(&p, &n);
        s->open = is_word(from, n, "begin") || is_word(from, n, "start");
    }
    if (ok && !read && leaves(st->sql, kind)) d->left = true;
    return ok;
}

// Whether this only asks how a change would run.
static bool plans_change(const char *sql) {
    size_t n;
    const char *p = sql, *from = word(&p, &n);
    if (!is_word(from, n, "explain")) return false;
    // How the plan is written stands in brackets before the statement.
    p = over_space(p, 'd');
    if (*p == '(' && !(p = strchr(p, ')'))) return false;
    if (*p == ')') p++;
    from = word(&p, &n);
    static const char *const changes[] = { "insert", "update", "delete", "merge", "create", "truncate" };
    for (size_t i = 0; i < sizeof changes / sizeof *changes; i++) if (is_word(from, n, changes[i])) return true;
    return false;
}

static void duck_run(Session *s, Request *q, Result *r) {
    Duck *d = s->conn;
    // It already ran, on this and on every other connection to the file.
    if (s->starting) return;
    bool read = (q->flags & BQL_READ_ONLY) != 0, trial = (q->flags & BQL_TRIAL) != 0, hand = (q->flags & BQL_HAND) != 0;
    bool whole = !read && (q->flags & (BQL_ALL_OR_NOTHING | BQL_TRIAL));
    if (!hand && !read && s->open) { result_fail(r, BQL_ERROR, "A transaction is open here. Commit it or roll it back first."); return; }
    // DuckDB plans a change only where one could run. Nothing runs, and an agent never gets the file like that.
    bool plan = read && trial && !s->agent && !s->open && q->statements == 1 && plans_change(q->list[0].sql);
    if (!duck_begin(d, !read || plan ? DUCK_WRITES : s->agent ? DUCK_GUARDED : DUCK_READS, r)) return;
    bool ours = (read && !s->open) || whole;
    bool ok = !ours || quiet(d, read && !plan ? "BEGIN TRANSACTION READ ONLY" : "BEGIN TRANSACTION", r);
    if (!ok) { duck_done(d); return; }
    if (!read) s->stage = 2;
    uint32_t i = 0;
    for (; i < q->statements && ok; i++) {
        const Statement *st = &q->list[i];
        // A statement that fails undoes itself here, when nothing came before it.
        bool begun = hand && !s->open && !controls(st->sql, 'd') && quiet(d, "BEGIN TRANSACTION", NULL);
        if (begun) s->open = true;
        ok = !s->cancelled && duck_one(s, q, st, r);
        if (ok && st->expected >= 0 && r->affected != (uint64_t)st->expected) {
            char text[200];
            snprintf(text, sizeof text, "This would have changed %llu %s instead of %lld, so nothing was changed. The row may have been changed or deleted by someone else.",
                     (unsigned long long)r->affected, r->affected == 1 ? "row" : "rows", (long long)st->expected);
            result_fail(r, BQL_ERROR, text);
            free(r->code);
            r->code = copy_text("conflict");
            ok = false;
        }
        if (!ok) {
            if (s->cancelled && r->status == BQL_OK) result_fail(r, BQL_CANCELLED, "Stopped.");
            if (begun) { quiet(d, "ROLLBACK", NULL); s->open = false; }
            break;
        }
        result_step(s, q, r, i);
    }
    r->failed_at = ok ? 0 : i;
    if (ours) {
        bool keep = ok && !read && !trial;
        if (keep) { if (!quiet(d, "COMMIT", r)) quiet(d, "ROLLBACK", NULL); }
        else quiet(d, "ROLLBACK", NULL);
    }
    d->holds = s->open || d->left;
    duck_done(d);
}

const Engine duck_engine = { duck_open, duck_run, duck_close, duck_cancel, duck_cancel, .loader = &duck_loader, .speaks = 'd', .title = "DuckDB", .tries = true };
