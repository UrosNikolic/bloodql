// DuckDB files, through the library that the computer has. It is loaded when the first file is opened, so the app is
// no larger and no slower to start for everybody else.
#include "engine.h"

#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// The part of DuckDB's C interface that is used here, written out so that building needs no header of theirs.
typedef uint64_t idx_t;
typedef struct { idx_t columns, rows, changed; void *data, *error, *internal; } DuckResult;
typedef union { struct { uint32_t length; char inlined[12]; } small; struct { uint32_t length; char prefix[4]; char *at; } large; } DuckText;
enum { DUCK_SELECT = 1, DUCK_EXPLAIN = 4, DUCK_TRANSACTION = 10, DUCK_PRAGMA = 17 };
enum { DUCK_BOOLEAN = 1, DUCK_TINYINT, DUCK_SMALLINT, DUCK_INTEGER, DUCK_BIGINT, DUCK_UTINYINT, DUCK_USMALLINT, DUCK_UINTEGER,
       DUCK_UBIGINT, DUCK_FLOAT, DUCK_DOUBLE, DUCK_TIMESTAMP, DUCK_DATE, DUCK_TIME, DUCK_INTERVAL, DUCK_HUGEINT, DUCK_VARCHAR,
       DUCK_BLOB, DUCK_DECIMAL };

#define DUCK(F) \
    F(int, duckdb_create_config, (void **)) \
    F(int, duckdb_set_config, (void *, const char *, const char *)) \
    F(void, duckdb_destroy_config, (void **)) \
    F(int, duckdb_open_ext, (const char *, void **, void *, char **)) \
    F(void, duckdb_close, (void **)) \
    F(int, duckdb_connect, (void *, void **)) \
    F(void, duckdb_disconnect, (void **)) \
    F(void, duckdb_interrupt, (void *)) \
    F(void, duckdb_free, (void *)) \
    F(int, duckdb_query, (void *, const char *, DuckResult *)) \
    F(idx_t, duckdb_extract_statements, (void *, const char *, void **)) \
    F(const char *, duckdb_extract_statements_error, (void *)) \
    F(void, duckdb_destroy_extracted, (void **)) \
    F(int, duckdb_prepare_extracted_statement, (void *, void *, idx_t, void **)) \
    F(int, duckdb_prepare, (void *, const char *, void **)) \
    F(const char *, duckdb_prepare_error, (void *)) \
    F(void, duckdb_destroy_prepare, (void **)) \
    F(int, duckdb_prepared_statement_type, (void *)) \
    F(int, duckdb_bind_varchar_length, (void *, idx_t, const char *, idx_t)) \
    F(int, duckdb_bind_null, (void *, idx_t)) \
    F(int, duckdb_execute_prepared_streaming, (void *, DuckResult *)) \
    F(const char *, duckdb_result_error, (DuckResult *)) \
    F(void, duckdb_destroy_result, (DuckResult *)) \
    F(idx_t, duckdb_column_count, (DuckResult *)) \
    F(const char *, duckdb_column_name, (DuckResult *, idx_t)) \
    F(int, duckdb_column_type, (DuckResult *, idx_t)) \
    F(idx_t, duckdb_rows_changed, (DuckResult *)) \
    F(int, duckdb_result_return_type, (DuckResult)) \
    F(void *, duckdb_fetch_chunk, (DuckResult)) \
    F(idx_t, duckdb_data_chunk_get_size, (void *)) \
    F(void *, duckdb_data_chunk_get_vector, (void *, idx_t)) \
    F(void *, duckdb_vector_get_data, (void *)) \
    F(uint64_t *, duckdb_vector_get_validity, (void *)) \
    F(void, duckdb_destroy_data_chunk, (void **))

#define DECLARE(out, name, in) static out (*name) in;
DUCK(DECLARE)

static bool loaded;
static pthread_mutex_t loading = PTHREAD_MUTEX_INITIALIZER;

static bool load(void) {
    pthread_mutex_lock(&loading);
    if (!loaded) {
        const char *const places[] = {
#ifdef __APPLE__
            "libduckdb.dylib", "/opt/homebrew/lib/libduckdb.dylib", "/usr/local/lib/libduckdb.dylib",
#else
            "libduckdb.so", "/usr/local/lib/libduckdb.so",
#endif
        };
        void *library = NULL;
        for (size_t i = 0; !library && i < sizeof places / sizeof *places; i++) library = dlopen(places[i], RTLD_NOW | RTLD_LOCAL);
        bool all = library != NULL;
#define FIND(out, name, in) if (all) all = (*(void **)&name = dlsym(library, #name)) != NULL;
        DUCK(FIND)
        loaded = all;
    }
    pthread_mutex_unlock(&loading);
    return loaded;
}

typedef struct { void *db, *con; } Duck;

static bool duck_open(Session *s, Result *r) {
    if (s->ssh && *s->ssh) { result_fail(r, BQL_ERROR, "DuckDB files can only be opened on this computer."); return false; }
    if (!load()) { result_fail(r, BQL_ERROR, "DuckDB is not installed. Install libduckdb, which Homebrew calls duckdb, and try again."); return false; }
    Duck *d = calloc(1, sizeof *d);
    if (!d) abort();
    void *config = NULL;
    char *why = NULL;
    duckdb_create_config(&config);
    // What an agent reads stays inside the database, and it cannot turn that back on.
    if (s->agent) {
        duckdb_set_config(config, "enable_external_access", "false");
        duckdb_set_config(config, "autoload_known_extensions", "false");
        duckdb_set_config(config, "lock_configuration", "true");
    }
    bool ok = !duckdb_open_ext(s->target, &d->db, config, &why) && !duckdb_connect(d->db, &d->con);
    duckdb_destroy_config(&config);
    if (!ok) {
        result_fail(r, BQL_ERROR, why ? why : "DuckDB could not open this file.");
        duckdb_free(why);
        if (d->db) duckdb_close(&d->db);
        free(d);
        return false;
    }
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
    if (!d) return;
    duckdb_disconnect(&d->con);
    duckdb_close(&d->db);
    free(d);
}

static void duck_cancel(Session *s) { if (s->conn) duckdb_interrupt(((Duck *)s->conn)->con); }

static bool quiet(Duck *d, const char *sql) {
    DuckResult result;
    bool ok = !duckdb_query(d->con, sql, &result);
    duckdb_destroy_result(&result);
    return ok;
}

static const char *type_name(int type) {
    static const char *const names[] = { "", "boolean", "tinyint", "smallint", "integer", "bigint", "utinyint", "usmallint", "uinteger",
        "ubigint", "float", "double", "timestamp", "date", "time", "interval", "hugeint", "varchar", "blob", "decimal", "timestamp_s",
        "timestamp_ms", "timestamp_ns", "enum", "list", "struct", "map", "uuid", "union", "bit", "time with time zone",
        "timestamp with time zone", "uhugeint", "array" };
    return type > 0 && type < (int)(sizeof names / sizeof *names) ? names[type] : "";
}

static bool is_number(int type) { return (type >= DUCK_TINYINT && type <= DUCK_DOUBLE) || type == DUCK_HUGEINT || type == DUCK_DECIMAL; }

// Only texts, truths and whole numbers arrive here. Everything else was made a text by DuckDB itself.
static void put(Result *r, int type, const void *data, idx_t row) {
    char small[32];
    int n = 0;
    switch (type) {
        case DUCK_VARCHAR: {
            const DuckText *t = (const DuckText *)data + row;
            uint32_t length = t->small.length;
            result_value(r, length <= 12 ? t->small.inlined : t->large.at, length, false);
            return;
        }
        case DUCK_BOOLEAN: n = snprintf(small, sizeof small, "%s", ((const uint8_t *)data)[row] ? "true" : "false"); break;
        case DUCK_INTEGER: n = snprintf(small, sizeof small, "%d", ((const int32_t *)data)[row]); break;
        case DUCK_BIGINT: n = snprintf(small, sizeof small, "%lld", (long long)((const int64_t *)data)[row]); break;
        case DUCK_DOUBLE: n = snprintf(small, sizeof small, "%.17g", ((const double *)data)[row]); break;
        default: break;
    }
    result_value(r, small, (size_t)n, n == 0);
}

// The same statement with every value made a text by DuckDB, or null when it cannot stand inside another one.
static void *as_text(Duck *d, const char *sql) {
    size_t n = strlen(sql);
    while (n && strchr("; \t\r\n", sql[n - 1])) n--;
    char *around = malloc(n + 64);
    if (!around) abort();
    sprintf(around, "SELECT COLUMNS(*)::VARCHAR FROM (%.*s\n)", (int)n, sql);
    void *statement = NULL;
    if (duckdb_prepare(d->con, around, &statement)) duckdb_destroy_prepare(&statement);
    free(around);
    return statement;
}

static void bind(void *statement, const Statement *st) {
    for (uint32_t i = 0; i < st->params; i++) {
        if (st->values[i]) duckdb_bind_varchar_length(statement, i + 1, st->values[i], st->sizes ? st->sizes[i] : strlen(st->values[i]));
        else duckdb_bind_null(statement, i + 1);
    }
}

// The app writes two things as SQLite takes them. A number is `@num1`, and to DuckDB `@` is another thing. A value
// that may be null is compared with `is ?`, which DuckDB calls `is not distinct from`.
static char *translated(const char *sql) {
    char *out = malloc(strlen(sql) * 5 + 1), *to = out, quote = 0;
    if (!out) abort();
    for (const char *at = sql; *at;) {
        if (quote) { if (*at == quote) quote = 0; }
        else if (*at == '\'' || *at == '"') quote = *at;
        else if (!strncasecmp(at, " is ?", 5)) { to = stpcpy(to, " is not distinct from ?"); at += 5; continue; }
        else if (!strncmp(at, "@num", 4) && at[4] >= '1' && at[4] <= '9') { *to++ = '?'; at += 4; continue; }
        *to++ = *at++;
    }
    *to = 0;
    return out;
}

static bool one(Session *s, Request *q, const Statement *st, Result *r) {
    Duck *d = s->conn;
    bool read = (q->flags & BQL_READ_ONLY) != 0;
    void *extracted = NULL, *statement = NULL;
    if (!strncasecmp(st->sql, "explain query plan", 18)) { result_fail(r, BQL_ERROR, "Plans of DuckDB are not read yet. Put explain before the statement and run it."); return false; }
    char *sql = translated(st->sql);
    idx_t many = duckdb_extract_statements(d->con, sql, &extracted);
    if (many != 1) {
        const char *why = many ? "Only one statement can run here." : duckdb_extract_statements_error(extracted);
        // Nothing but a comment is nothing to do.
        bool nothing = !many && (!why || !*why);
        if (!nothing) result_fail(r, BQL_ERROR, why);
        duckdb_destroy_extracted(&extracted);
        free(sql);
        return nothing;
    }
    bool ok = !duckdb_prepare_extracted_statement(d->con, extracted, 0, &statement);
    duckdb_destroy_extracted(&extracted);
    if (!ok) result_fail(r, BQL_ERROR, duckdb_prepare_error(statement));
    int kind = ok ? duckdb_prepared_statement_type(statement) : 0;
    // A transaction that only reads could be ended by the statement itself, so only these get in.
    if (ok && read && kind != DUCK_SELECT && kind != DUCK_EXPLAIN && kind != DUCK_PRAGMA) {
        result_fail(r, BQL_ERROR, "Only reading is allowed here.");
        ok = false;
    }
    // The columns keep the types that the statement itself has.
    DuckResult typed = { 0 };
    int *types = NULL;
    if (ok && kind == DUCK_SELECT) {
        void *around = as_text(d, sql);
        if (around) {
            bind(statement, st);
            ok = !duckdb_execute_prepared_streaming(statement, &typed);
            if (!ok) result_fail(r, BQL_ERROR, duckdb_result_error(&typed));
            idx_t columns = ok ? duckdb_column_count(&typed) : 0;
            types = calloc(columns + 1, sizeof *types);
            if (!types) abort();
            for (idx_t i = 0; i < columns; i++) types[i] = duckdb_column_type(&typed, i);
            duckdb_destroy_result(&typed);
            duckdb_destroy_prepare(&statement);
            statement = around;
        }
    }
    DuckResult result = { 0 };
    bool ran = false;
    if (ok) {
        bind(statement, st);
        ran = true;
        ok = !duckdb_execute_prepared_streaming(statement, &result);
        if (!ok) result_fail(r, BQL_ERROR, duckdb_result_error(&result));
    }
    // A change answers with one number, which is how many rows it changed. DuckDB says which of the two it is.
    bool rows = ok && duckdb_result_return_type(result) == 3;
    idx_t columns = rows ? duckdb_column_count(&result) : 0;
    if (columns) {
        result_columns(r, (uint32_t)columns);
        for (idx_t i = 0; i < columns; i++) {
            r->names[i] = copy_text(duckdb_column_name(&result, i));
            r->types[i] = copy_text(type_name(types ? types[i] : duckdb_column_type(&result, i)));
        }
    }
    while (ok && columns) {
        void *chunk = duckdb_fetch_chunk(result);
        if (!chunk) {
            const char *why = duckdb_result_error(&result);
            if (why && *why) { result_fail(r, BQL_ERROR, why); ok = false; }
            break;
        }
        idx_t size = duckdb_data_chunk_get_size(chunk);
        for (idx_t y = 0; y < size; y++) {
            if (q->max_rows && r->rows >= q->max_rows) { r->truncated = true; break; }
            for (idx_t i = 0; i < columns; i++) {
                void *vector = duckdb_data_chunk_get_vector(chunk, i);
                const uint64_t *valid = duckdb_vector_get_validity(vector);
                r->raw = r->flow && is_number(types ? types[i] : duckdb_column_type(&result, i));
                if (valid && !(valid[y / 64] >> (y % 64) & 1)) result_value(r, "", 0, true);
                else put(r, duckdb_column_type(&result, i), duckdb_vector_get_data(vector), y);
            }
        }
        duckdb_destroy_data_chunk(&chunk);
        if (r->truncated) break;
    }
    if (ok) r->affected = columns ? r->rows : duckdb_rows_changed(&result);
    // A change that was streamed is only counted once its answer is read.
    if (ok && !columns) {
        void *chunk = duckdb_fetch_chunk(result);
        if (chunk) {
            if (duckdb_data_chunk_get_size(chunk) && duckdb_column_type(&result, 0) == DUCK_BIGINT)
                r->affected = (uint64_t)*(int64_t *)duckdb_vector_get_data(duckdb_data_chunk_get_vector(chunk, 0));
            duckdb_destroy_data_chunk(&chunk);
        }
        const char *why = duckdb_result_error(&result);
        if (why && *why) { result_fail(r, BQL_ERROR, why); ok = false; }
    }
    if (ok && kind == DUCK_TRANSACTION) s->open = strncasecmp(st->sql + strspn(st->sql, " \t\r\n"), "begin", 5) == 0 || strncasecmp(st->sql + strspn(st->sql, " \t\r\n"), "start", 5) == 0;
    if (ran) duckdb_destroy_result(&result);
    if (statement) duckdb_destroy_prepare(&statement);
    free(types);
    free(sql);
    return ok;
}

static void duck_run(Session *s, Request *q, Result *r) {
    Duck *d = s->conn;
    bool read = (q->flags & BQL_READ_ONLY) != 0, trial = (q->flags & BQL_TRIAL) != 0;
    bool whole = !read && (q->flags & (BQL_ALL_OR_NOTHING | BQL_TRIAL));
    bool hand = (q->flags & BQL_HAND) != 0;
    if (!hand && !read && s->open) { result_fail(r, BQL_ERROR, "A transaction is open here. Commit it or roll it back first."); return; }
    bool ours = (read && !s->open) || whole;
    if (ours && !quiet(d, read ? "BEGIN TRANSACTION READ ONLY" : "BEGIN TRANSACTION")) { result_fail(r, BQL_ERROR, "DuckDB could not begin a transaction."); return; }
    if (!read) s->stage = 2;
    bool ok = true;
    uint32_t i = 0;
    for (; i < q->statements && ok; i++) {
        const Statement *st = &q->list[i];
        if (hand && !s->open && !controls(st->sql, 's') && quiet(d, "BEGIN TRANSACTION")) s->open = true;
        ok = one(s, q, st, r);
        if (ok && st->expected >= 0 && r->affected != (uint64_t)st->expected) {
            result_fail(r, BQL_ERROR, "Another number of rows would have changed, so nothing was changed. The row may have been changed or deleted by someone else.");
            free(r->code);
            r->code = copy_text("conflict");
            ok = false;
        }
        if (!ok) break;
        result_step(s, q, r, i);
    }
    r->failed_at = ok ? 0 : i;
    if (ours) {
        bool keep = ok && !read && !trial;
        if (!quiet(d, keep ? "COMMIT" : "ROLLBACK") && keep) result_fail(r, BQL_ERROR, "DuckDB could not keep these changes.");
    }
}

const Engine duck_engine = { duck_open, duck_run, duck_close, duck_cancel, duck_cancel, .speaks = 's', .title = "DuckDB", .tries = true };
