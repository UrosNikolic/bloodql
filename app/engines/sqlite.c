#include "load.h"

#include <errno.h>
#include <math.h>

#define SQLITE_ENABLE_COLUMN_METADATA 1
#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static bool sqlite_open(Session *s, Result *r) {
    sqlite3 *db = NULL;
    // A missing file is an error. Opening must never create one.
    int rc = sqlite3_open_v2(s->target, &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_NOMUTEX | SQLITE_OPEN_URI, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_exec(db, "SELECT count(*) FROM sqlite_master", NULL, NULL, NULL);
    // Its own words do not say what is wrong with the path.
    if (rc == SQLITE_CANTOPEN && strncmp(s->target, "file:", 5) && access(s->target, F_OK) != 0 && errno == ENOENT) {
        char said[1100];
        snprintf(said, sizeof said, "There is no file at %.1000s.", s->target);
        result_fail(r, BQL_LOST, said);
        sqlite3_close(db);
        return false;
    }
    if (rc != SQLITE_OK) {
        result_fail(r, BQL_LOST, db ? sqlite3_errmsg(db) : "Out of memory.");
        sqlite3_close(db);
        return false;
    }
    sqlite3_busy_timeout(db, 5000);
    sqlite3_exec(db, "PRAGMA foreign_keys = ON", NULL, NULL, NULL);
    pthread_mutex_lock(&s->lock);
    s->conn = db;
    pthread_mutex_unlock(&s->lock);
    return true;
}

static void sqlite_close(Session *s) {
    pthread_mutex_lock(&s->lock);
    sqlite3 *db = s->conn;
    s->conn = NULL;
    pthread_mutex_unlock(&s->lock);
    sqlite3_close_v2(db);
}

static void sqlite_cancel(Session *s) { if (s->conn) sqlite3_interrupt(s->conn); }

static void failure(sqlite3 *db, Result *r) {
    int offset = sqlite3_error_offset(db);
    result_fail(r, BQL_ERROR, sqlite3_errmsg(db));
    char code[16];
    snprintf(code, sizeof code, "%d", sqlite3_extended_errcode(db));
    free(r->code);
    r->code = copy_text(code);
    r->position = offset < 0 ? 0 : (uint32_t)offset + 1;
}

static bool one(sqlite3 *db, Request *q, const Statement *st, Result *r) {
    sqlite3_stmt *stmt = NULL;
    const char *rest = NULL;
    if (sqlite3_prepare_v2(db, st->sql, -1, &stmt, &rest) != SQLITE_OK) {
        failure(db, r);
        return false;
    }
    // SQLite runs only the first statement of a text. Refuse the rest instead of skipping it.
    while (rest && *rest) {
        sqlite3_stmt *second = NULL;
        const char *from = rest;
        int rc = sqlite3_prepare_v2(db, from, -1, &second, &rest);
        sqlite3_finalize(second);
        if (rc != SQLITE_OK || second) {
            sqlite3_finalize(stmt);
            result_fail(r, BQL_ERROR, "Only one statement can run here.");
            return false;
        }
        if (rest == from) break;
    }
    if (!stmt) return true;
    for (uint32_t i = 0; i < st->params; i++) {
        const char *name = sqlite3_bind_parameter_name(stmt, (int)i + 1);
        if (st->values[i] && name && !strncmp(name, "@num", 4)) {
            // A number is bound as one. SQLite then gives it the type of the column it stands beside.
            char *end;
            errno = 0;
            long long whole = strtoll(st->values[i], &end, 10);
            if (!*end && !errno) sqlite3_bind_int64(stmt, (int)i + 1, whole);
            else sqlite3_bind_double(stmt, (int)i + 1, strtod(st->values[i], NULL));
        } else if (st->values[i]) sqlite3_bind_text(stmt, (int)i + 1, st->values[i], -1, SQLITE_STATIC);
        else sqlite3_bind_null(stmt, (int)i + 1);
    }
    int columns = sqlite3_column_count(stmt);
    int64_t before = sqlite3_total_changes64(db);
    if (columns) {
        result_columns(r, (uint32_t)columns);
        for (int i = 0; i < columns; i++) {
            const char *type = sqlite3_column_decltype(stmt, i);
            r->names[i] = copy_text(sqlite3_column_name(stmt, i));
            r->types[i] = copy_text(type);
            const char *table = sqlite3_column_table_name(stmt, i), *origin = sqlite3_column_origin_name(stmt, i);
            if (table && origin) {
                size_t n = strlen(table) + strlen(origin) + 3;
                r->places[i] = malloc(n);
                if (!r->places[i]) abort();
                snprintf(r->places[i], n, "\n%s\n%s", table, origin);
            }
            for (char *p = r->types[i]; *p; p++) if (*p >= 'A' && *p <= 'Z') *p = (char)(*p + 32);
        }
    }
    int rc;
    while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        if ((q->max_rows && r->rows >= q->max_rows) || r->truncated) {
            r->truncated = true;
            if (sqlite3_stmt_readonly(stmt)) { rc = SQLITE_DONE; break; }
            continue;
        }
        for (int i = 0; i < columns; i++) {
            int kind = sqlite3_column_type(stmt, i);
            // What was worked out has no type of its own, so the first value tells a file what to expect.
            if (r->flow && r->rows == 0 && !*r->types[i]) { free(r->types[i]); r->types[i] = copy_text(kind == SQLITE_INTEGER ? "integer" : kind == SQLITE_FLOAT ? "real" : ""); }
            if (kind == SQLITE_BLOB) {
                // Shown the way it is written in SQL, since raw bytes are not text.
                const unsigned char *data = sqlite3_column_blob(stmt, i);
                int n = sqlite3_column_bytes(stmt, i);
                char *hex = malloc((size_t)n * 2 + 4);
                if (!hex) abort();
                hex[0] = 'x'; hex[1] = '\'';
                for (int k = 0; k < n; k++) snprintf(hex + 2 + k * 2, 3, "%02x", data[k]);
                hex[2 + n * 2] = '\'';
                r->raw = true;
                result_value(r, hex, (size_t)n * 2 + 3, false);
                free(hex);
            } else {
                double real = kind == SQLITE_FLOAT ? sqlite3_column_double(stmt, i) : 0;
                const char *text = (const char *)sqlite3_column_text(stmt, i);
                size_t n = (size_t)sqlite3_column_bytes(stmt, i);
                char exact[40];
                // SQLite writes 15 digits, which is not always the same number.
                if (kind == SQLITE_FLOAT && isfinite(real) && strtod(text, NULL) != real) {
                    n = (size_t)snprintf(exact, sizeof exact, "%.16g", real);
                    if (strtod(exact, NULL) != real) n = (size_t)snprintf(exact, sizeof exact, "%.17g", real);
                    text = exact;
                }
                // A number is one here whatever the column says.
                r->raw = r->flow && (kind == SQLITE_INTEGER || kind == SQLITE_FLOAT);
                result_value(r, text, n, kind == SQLITE_NULL);
            }
        }
    }
    bool ok = rc == SQLITE_DONE;
    if (!ok) failure(db, r);
    r->affected = ok ? (sqlite3_stmt_readonly(stmt) ? r->rows : (uint64_t)(sqlite3_total_changes64(db) - before)) : 0;
    sqlite3_finalize(stmt);
    return ok;
}

static bool quiet(sqlite3 *db, Result *r, char *sql) {
    bool ok = sql && sqlite3_exec(db, sql, NULL, NULL, NULL) == SQLITE_OK;
    if (!ok) failure(db, r);
    sqlite3_free(sql);
    return ok;
}

static int64_t ask_number(sqlite3 *db, char *sql) {
    sqlite3_stmt *stmt = NULL;
    int64_t n = 0;
    if (sql && sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) == SQLITE_OK && sqlite3_step(stmt) == SQLITE_ROW) n = sqlite3_column_int64(stmt, 0);
    sqlite3_finalize(stmt);
    sqlite3_free(sql);
    return n;
}

// The order SQLite's own documentation gives for changes that `alter table` cannot make. The new table is
// made under another name, filled, and put in the place of the old one with its indexes and triggers.
static bool rebuild(sqlite3 *db, const Statement *st, Result *r) {
    const char *table = st->values[0], *made = st->values[1];
    char *names = NULL;
    sqlite3_stmt *stmt = NULL;
    sqlite3_str *after = sqlite3_str_new(db);
    char *ask = sqlite3_mprintf("SELECT sql FROM sqlite_schema WHERE tbl_name = %Q AND type IN ('index', 'trigger') AND sql IS NOT NULL ORDER BY type, rowid", table);
    bool ok = ask && sqlite3_prepare_v2(db, ask, -1, &stmt, NULL) == SQLITE_OK;
    while (ok && sqlite3_step(stmt) == SQLITE_ROW) sqlite3_str_appendf(after, "%s;\n", sqlite3_column_text(stmt, 0));
    sqlite3_finalize(stmt);
    sqlite3_free(ask);
    if (!ok) failure(db, r);
    int64_t next = ask_number(db, sqlite3_mprintf("SELECT seq FROM sqlite_sequence WHERE name = %Q", table));
    ok = ok && quiet(db, r, sqlite3_mprintf("%s", st->sql));
    if (ok) {
        // Columns that are worked out from others fill themselves.
        ask = sqlite3_mprintf("SELECT group_concat('\"' || replace(n.name, '\"', '\"\"') || '\"', ', ') FROM pragma_table_xinfo(%Q) n JOIN pragma_table_xinfo(%Q) o ON o.name = n.name WHERE n.hidden = 0", made, table);
        ok = ask && sqlite3_prepare_v2(db, ask, -1, &stmt, NULL) == SQLITE_OK && sqlite3_step(stmt) == SQLITE_ROW;
        if (ok) names = sqlite3_mprintf("%s", sqlite3_column_text(stmt, 0));
        else failure(db, r);
        sqlite3_finalize(stmt);
        sqlite3_free(ask);
    }
    int64_t before = ok ? ask_number(db, sqlite3_mprintf("SELECT count(*) FROM \"%w\"", table)) : 0;
    ok = ok && quiet(db, r, sqlite3_mprintf("INSERT INTO \"%w\" (%s) SELECT %s FROM \"%w\"", made, names, names, table));
    if (ok && ask_number(db, sqlite3_mprintf("SELECT count(*) FROM \"%w\"", made)) != before) {
        result_fail(r, BQL_ERROR, "Not every row could be moved, so nothing was changed.");
        ok = false;
    }
    ok = ok && quiet(db, r, sqlite3_mprintf("DROP TABLE \"%w\"", table));
    // Otherwise views and triggers that use the table would stop the renaming, because it is gone right now.
    sqlite3_exec(db, "PRAGMA legacy_alter_table = ON", NULL, NULL, NULL);
    ok = ok && quiet(db, r, sqlite3_mprintf("ALTER TABLE \"%w\" RENAME TO \"%w\"", made, table));
    sqlite3_exec(db, "PRAGMA legacy_alter_table = OFF", NULL, NULL, NULL);
    char *rest = sqlite3_str_finish(after);
    if (ok && rest) ok = quiet(db, r, sqlite3_mprintf("%s", rest));
    sqlite3_free(rest);
    if (ok && next) ok = quiet(db, r, sqlite3_mprintf("UPDATE sqlite_sequence SET seq = max(seq, %lld) WHERE name = %Q", (long long)next, table));
    sqlite3_free(names);
    return ok;
}

static void sqlite_run(Session *s, Request *q, Result *r) {
    sqlite3 *db = s->conn;
    bool read = (q->flags & BQL_READ_ONLY) != 0, whole = !read && (q->flags & BQL_ALL_OR_NOTHING);
    bool hand = (q->flags & BQL_HAND) != 0;
    if (!hand && !read && !sqlite3_get_autocommit(db)) {
        result_fail(r, BQL_ERROR, "A transaction is open here. Commit it or roll it back first.");
        return;
    }
    sqlite3_exec(db, "PRAGMA query_only = OFF", NULL, NULL, NULL);
    // Attaching would create a missing file, even while reading.
    sqlite3_limit(db, SQLITE_LIMIT_ATTACHED, read ? 0 : 10);
    bool links = (q->flags & BQL_REBUILD) != 0;
    int64_t broken = links ? ask_number(db, sqlite3_mprintf("SELECT count(*) FROM pragma_foreign_key_check")) : 0;
    // This has no effect inside a transaction, so it comes first.
    if (links) sqlite3_exec(db, "PRAGMA foreign_keys = OFF", NULL, NULL, NULL);
    if (whole && sqlite3_exec(db, "BEGIN IMMEDIATE", NULL, NULL, NULL) != SQLITE_OK) {
        failure(db, r);
        if (links) sqlite3_exec(db, "PRAGMA foreign_keys = ON", NULL, NULL, NULL);
        return;
    }
    bool ok = true;
    uint32_t i = 0;
    for (; i < q->statements && ok; i++) {
        // SQLite refuses every write while this is on. It is set again before each statement, in
        // case the one before turned it off.
        if (read) sqlite3_exec(db, "PRAGMA query_only = ON", NULL, NULL, NULL);
        const Statement *st = &q->list[i];
        // A statement that fails undoes itself here, and stopping one ends the whole transaction.
        bool ours = hand && sqlite3_get_autocommit(db) && !controls(st->sql, 's');
        if (ours) sqlite3_exec(db, "BEGIN", NULL, NULL, NULL);
        ok = links && st->params == 2 && sqlite3_strnicmp(st->sql, "create table", 12) == 0 ? rebuild(db, st, r) : one(db, q, st, r);
        if (ours && !ok && !sqlite3_get_autocommit(db)) sqlite3_exec(db, "ROLLBACK", NULL, NULL, NULL);
        s->open = !whole && !sqlite3_get_autocommit(db);
        if (ok && q->list[i].expected >= 0 && r->affected != (uint64_t)q->list[i].expected) {
            char text[160];
            snprintf(text, sizeof text, "This would have changed %llu %s instead of %lld, so nothing was changed. The row may have been changed or deleted by someone else.",
                     (unsigned long long)r->affected, r->affected == 1 ? "row" : "rows", (long long)q->list[i].expected);
            result_fail(r, BQL_ERROR, text);
            free(r->code);
            r->code = copy_text("conflict");
            ok = false;
        }
        if (!ok) break;
        result_step(s, q, r, i);
    }
    r->failed_at = ok ? 0 : i;
    if (ok && links && ask_number(db, sqlite3_mprintf("SELECT count(*) FROM pragma_foreign_key_check")) > broken) {
        result_fail(r, BQL_ERROR, "Rows in other tables would no longer point at anything, so nothing was changed.");
        ok = false;
    }
    if (whole) {
        if (ok && sqlite3_exec(db, "COMMIT", NULL, NULL, NULL) != SQLITE_OK) {
            failure(db, r);
            ok = false;
        }
        if (!ok && !sqlite3_get_autocommit(db)) sqlite3_exec(db, "ROLLBACK", NULL, NULL, NULL);
    }
    if (links) sqlite3_exec(db, "PRAGMA foreign_keys = ON", NULL, NULL, NULL);
}

// ---- rows from a file

// The statements that put a row in, look whether its key is there, and change the row that has it.
typedef struct { sqlite3_stmt *put, *known, *change; } SqliteLoad;

static void sqlite_forget(Load *l) {
    SqliteLoad *own = l->own;
    if (!own) return;
    sqlite3_finalize(own->put);
    sqlite3_finalize(own->known);
    sqlite3_finalize(own->change);
    free(own);
    l->own = NULL;
}

static bool sqlite_no_load(Session *s, Load *l, Result *r) {
    failure(s->conn, r);
    sqlite_forget(l);
    sqlite3_exec(s->conn, "ROLLBACK", NULL, NULL, NULL);
    sqlite3_exec(s->conn, "PRAGMA foreign_keys = ON", NULL, NULL, NULL);
    return false;
}

static bool sqlite_load_begin(Session *s, Load *l, Result *r) {
    sqlite3 *db = s->conn;
    if (!sqlite3_get_autocommit(db)) {
        result_fail(r, BQL_ERROR, "A transaction is open here. Commit it or roll it back first.");
        return false;
    }
    sqlite3_exec(db, "PRAGMA query_only = OFF", NULL, NULL, NULL);
    // A new table may point at one that is made after it. Whoever makes several looks at the links at the end.
    if (*l->before) sqlite3_exec(db, "PRAGMA foreign_keys = OFF", NULL, NULL, NULL);
    if (sqlite3_exec(db, "BEGIN IMMEDIATE", NULL, NULL, NULL) != SQLITE_OK || (*l->before && sqlite3_exec(db, l->before, NULL, NULL, NULL) != SQLITE_OK)) {
        failure(db, r);
        if (!sqlite3_get_autocommit(db)) sqlite3_exec(db, "ROLLBACK", NULL, NULL, NULL);
        sqlite3_exec(db, "PRAGMA foreign_keys = ON", NULL, NULL, NULL);
        return false;
    }
    SqliteLoad *own = calloc(1, sizeof *own);
    if (!own) abort();
    l->own = own;
    if (l->there == THERE_COUNT) {
        load_make_waiting(l, &l->other);
        buf_add(&l->other, "", 1);
        if (sqlite3_exec(db, l->other.data, NULL, NULL, NULL) != SQLITE_OK) return sqlite_no_load(s, l, r);
        l->other.len = 0;
        buf_say(&l->other, "INSERT INTO ");
        load_waiting(l, &l->other);
    } else load_names(l, &l->other, "INSERT INTO ");
    buf_say(&l->other, " VALUES (");
    for (uint32_t i = 0; i < l->count; i++) buf_say(&l->other, i ? ", ?" : "?");
    buf_say(&l->other, ")");
    if (l->there == THERE_STAY || l->there == THERE_PUT) {
        // Each key is looked up, and what is there is changed by itself, so a file may leave out what a new row would need.
        Buf ask = { 0 }, set = { 0 };
        buf_say(&ask, "SELECT 1 FROM ");
        buf_say(&ask, l->table);
        buf_say(&ask, " WHERE ");
        load_each(l, &ask, KEYS, " AND ", "@ = ?#");
        buf_add(&ask, "", 1);
        bool good = sqlite3_prepare_v2(db, ask.data, -1, &own->known, NULL) == SQLITE_OK;
        ask.len = 0;
        if (good && l->there == THERE_PUT && load_each(l, &set, OTHERS, ", ", "@ = ?#")) {
            buf_say(&ask, "UPDATE ");
            buf_say(&ask, l->table);
            buf_say(&ask, " SET ");
            buf_add(&ask, set.data, set.len);
            buf_say(&ask, " WHERE ");
            load_each(l, &ask, KEYS, " AND ", "@ = ?#");
            buf_add(&ask, "", 1);
            good = sqlite3_prepare_v2(db, ask.data, -1, &own->change, NULL) == SQLITE_OK;
        }
        free(ask.data);
        free(set.data);
        if (!good) return sqlite_no_load(s, l, r);
    }
    buf_add(&l->other, "", 1);
    if (sqlite3_prepare_v2(db, l->other.data, -1, &own->put, NULL) != SQLITE_OK) return sqlite_no_load(s, l, r);
    return true;
}

static void sqlite_bind_one(sqlite3_stmt *stmt, int at, int as, const char *p, uint64_t n, int kind) {
    if (as == 0) sqlite3_bind_null(stmt, at);
    else if (as == 2) sqlite3_bind_blob64(stmt, at, p, n, SQLITE_STATIC);
    else if (as == 1) sqlite3_bind_text64(stmt, at, p, n, SQLITE_STATIC, SQLITE_UTF8);
    else {
        // A number is one here, even in a column that says nothing about what it holds.
        char small[64], *end;
        bool whole = n < sizeof small && !memchr(p, '.', n) && !memchr(p, 'e', n) && !memchr(p, 'E', n);
        snprintf(small, sizeof small, "%.*s", (int)(n < 63 ? n : 63), p);
        errno = 0;
        long long v = whole ? strtoll(small, &end, 10) : 0;
        double real = whole && !errno ? 0 : strtod(small, &end);
        // Digits that a number cannot keep stay a text rather than being lost.
        if (whole && !errno) sqlite3_bind_int64(stmt, at, v);
        else if (n < sizeof small && (kind == KIND_REAL || (n <= 16 && isfinite(real)))) sqlite3_bind_double(stmt, at, real);
        else sqlite3_bind_text64(stmt, at, p, n, SQLITE_STATIC, SQLITE_UTF8);
    }
}

// Values that a statement has no place for are refused by SQLite itself, and nothing else happens.
static void sqlite_bind_row(sqlite3_stmt *stmt, const Load *l, const char *p, bool keys) {
    for (uint32_t i = 0; i < l->count; i++) {
        uint64_t n;
        int as = *p++;
        memcpy(&n, p, 8);
        p += 8;
        if (!keys || l->targets[i].key) sqlite_bind_one(stmt, (int)i + 1, as, p, n, l->targets[i].kind);
        p += n;
    }
}

static bool sqlite_load_send(Session *s, Load *l, Result *r) {
    sqlite3 *db = s->conn;
    SqliteLoad *own = l->own;
    for (uint32_t y = 0; y < l->many; y++) {
        const char *row = l->rows.data + l->starts[l->from + y];
        sqlite3_stmt *stmt = own->put;
        bool there = false;
        if (own->known) {
            sqlite_bind_row(own->known, l, row, true);
            there = sqlite3_step(own->known) == SQLITE_ROW;
            sqlite3_reset(own->known);
            // Without a statement for it, a row that is there stays as it is.
            if (there) stmt = own->change;
            if (!stmt) continue;
        }
        sqlite_bind_row(stmt, l, row, false);
        int rc = sqlite3_step(stmt);
        if (rc != SQLITE_DONE) {
            failure(db, r);
            int why = sqlite3_errcode(db) & 255;
            sqlite3_reset(stmt);
            l->done = y;
            l->fault = 0;
            l->fatal = why != SQLITE_CONSTRAINT && why != SQLITE_MISMATCH && why != SQLITE_TOOBIG;
            return false;
        }
        sqlite3_reset(stmt);
        l->fresh += own->known && !there;
    }
    return true;
}

static bool sqlite_load_end(Session *s, Load *l, Result *r, bool keep) {
    sqlite3 *db = s->conn;
    sqlite_forget(l);
    if (keep && sqlite3_exec(db, "COMMIT", NULL, NULL, NULL) != SQLITE_OK) {
        failure(db, r);
        keep = false;
    }
    if (!keep && !sqlite3_get_autocommit(db)) sqlite3_exec(db, "ROLLBACK", NULL, NULL, NULL);
    sqlite3_exec(db, "PRAGMA foreign_keys = ON", NULL, NULL, NULL);
    return keep;
}

static bool sqlite_statement(Session *s, Request *q, const Statement *st, Result *r) { return one(s->conn, q, st, r); }

const Loader sqlite_loader = { 4 << 20, 50000, sqlite_load_begin, sqlite_load_send, sqlite_load_end, sqlite_statement, NULL };

const Engine sqlite_engine = { sqlite_open, sqlite_run, sqlite_close, sqlite_cancel, .loader = &sqlite_loader };
