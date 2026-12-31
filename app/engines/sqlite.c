#include "begin.h"
#include "far.h"
#include "load.h"
#include "read.h"

#include <errno.h>
#include <math.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool sqlite_open(Session *s, Result *r) {
    Lite *db = lite_open(s, r);
    if (!db) return false;
    lite_tell(db, "PRAGMA foreign_keys = ON");
    pthread_mutex_lock(&s->lock);
    s->conn = db;
    pthread_mutex_unlock(&s->lock);
    return true;
}

static void sqlite_close(Session *s) {
    pthread_mutex_lock(&s->lock);
    Lite *db = s->conn;
    s->conn = NULL;
    pthread_mutex_unlock(&s->lock);
    lite_close(db);
}

static void sqlite_cancel(Session *s) { if (s->conn) lite_stop(s->conn); }
static void sqlite_cut(Session *s) { lite_cut(s->conn); }

static void failure(Lite *db, Result *r) {
    int offset = lite_offset(db);
    result_fail(r, lite_lost(db) || lite_extended(db) == SQLITE_READONLY_DBMOVED ? BQL_LOST : BQL_ERROR, lite_plain(db));
    char code[16];
    snprintf(code, sizeof code, "%d", lite_extended(db));
    free(r->code);
    r->code = copy_text(code);
    r->position = offset < 0 ? 0 : (uint32_t)offset + 1;
}

bool lite_one(Lite *db, Request *q, const Statement *st, Result *r) {
    LiteStmt *stmt = NULL;
    const char *rest = NULL;
    if (lite_prepare(db, st->sql, &stmt, &rest) != SQLITE_OK) {
        failure(db, r);
        return false;
    }
    // SQLite runs only the first statement of a text. Refuse the rest instead of skipping it.
    while (rest && *rest) {
        LiteStmt *second = NULL;
        const char *from = rest;
        int rc = lite_prepare(db, from, &second, &rest);
        lite_finalize(second);
        if (rc != SQLITE_OK || second) {
            lite_finalize(stmt);
            result_fail(r, BQL_ERROR, "Only one statement can run here.");
            return false;
        }
        if (rest == from) break;
    }
    if (!stmt) return true;
    for (uint32_t i = 0; i < st->params; i++) {
        const char *name = lite_param(stmt, (int)i + 1);
        if (st->values[i] && name && !strncmp(name, "@num", 4)) {
            // A number is bound as one. SQLite then gives it the type of the column it stands beside.
            char *end;
            errno = 0;
            long long whole = strtoll(st->values[i], &end, 10);
            if (!*end && !errno) lite_bind_whole(stmt, (int)i + 1, whole);
            else lite_bind_real(stmt, (int)i + 1, strtod(st->values[i], NULL));
        } else if (st->values[i]) lite_bind_text(stmt, (int)i + 1, st->values[i], st->sizes ? st->sizes[i] : strlen(st->values[i]));
        else lite_bind_null(stmt, (int)i + 1);
    }
    int columns = lite_columns(stmt);
    int64_t before = lite_changes(db);
    if (columns) {
        result_columns(r, (uint32_t)columns);
        for (int i = 0; i < columns; i++) {
            const char *type = lite_about(stmt, i, LITE_TYPE);
            r->names[i] = copy_text(lite_about(stmt, i, LITE_NAME));
            r->types[i] = copy_text(type);
            const char *table = lite_about(stmt, i, LITE_TABLE), *origin = lite_about(stmt, i, LITE_ORIGIN);
            const char *better = db->type && table && origin ? db->type(db->who, table, origin) : NULL;
            if (better) { free(r->types[i]); r->types[i] = copy_text(better); }
            const char *called = db->called && table && origin && !strcmp(origin, r->names[i]) ? db->called(db->who, table, origin) : NULL;
            if (called) result_called(r, (uint32_t)i, called);
            if (table && origin) {
                size_t n = strlen(table) + strlen(origin) + 3;
                r->places[i] = malloc(n);
                if (!r->places[i]) abort();
                snprintf(r->places[i], n, "\n%s\n%s", table, origin);
            }
            for (char *p = r->types[i]; *p; p++) if (*p >= 'A' && *p <= 'Z') *p = (char)(*p + 32);
        }
    }
    // A row more than what is shown says that there are more.
    uint32_t ahead = !lite_reads(stmt) || !q->max_rows || q->max_rows > 5000 ? 5000 : (uint32_t)q->max_rows + 1;
    int rc;
    // What a column that was worked out holds. 1 is whole numbers, 2 is others, 4 is anything else.
    // An engine of ours says `true` and `false`, and writes a number without a point where there are no others.
    uint8_t *ways = db->type && columns ? calloc((size_t)columns, 1) : NULL;
    for (int i = 0; ways && i < columns; i++) ways[i] = !strcmp(r->types[i], "boolean") ? 1 : !*r->types[i] || !strcmp(r->types[i], "number") ? 2 : 0;
    uint8_t *holds = r->flow || !columns ? NULL : calloc((size_t)columns, 1);
    while ((rc = lite_step(stmt, ahead)) == SQLITE_ROW) {
        if ((q->max_rows && r->rows >= q->max_rows) || r->truncated) {
            r->truncated = true;
            if (lite_reads(stmt)) { rc = SQLITE_DONE; break; }
            continue;
        }
        for (int i = 0; i < columns; i++) {
            int kind = lite_kind(stmt, i);
            // What was worked out has no type of its own, so the first value tells a file what to expect.
            if (r->flow && r->rows == 0 && !*r->types[i]) { free(r->types[i]); r->types[i] = copy_text(kind == SQLITE_INTEGER ? "integer" : kind == SQLITE_FLOAT ? "real" : ""); }
            if (holds && kind != SQLITE_NULL) holds[i] |= kind == SQLITE_INTEGER ? 1 : kind == SQLITE_FLOAT ? 2 : 4;
            if (kind == SQLITE_BLOB) {
                // Shown the way it is written in SQL, since raw bytes are not text.
                size_t n;
                const unsigned char *data = (const unsigned char *)lite_text(stmt, i, &n);
                char *hex = malloc(n * 2 + 4);
                if (!hex) abort();
                hex[0] = 'x'; hex[1] = '\'';
                hex_of(hex + 2, data, n);
                hex[2 + n * 2] = '\'';
                r->raw = true;
                result_value(r, hex, (size_t)n * 2 + 3, false);
                free(hex);
            } else {
                double real = kind == SQLITE_FLOAT ? lite_real(stmt, i) : 0;
                // SQLite forgets this when it makes a text of a number, so it is asked first.
                unsigned mark = ways ? sqlite3_value_subtype(sqlite3_column_value(stmt->here, i)) : 0;
                size_t n;
                const char *text = lite_text(stmt, i, &n);
                char exact[40];
                // As few digits as give the same number again. SQLite writes 15 or 17, depending on how old it is.
                if (kind == SQLITE_FLOAT && isfinite(real)) {
                    sqlite3_snprintf(sizeof exact, exact, "%!.15g", real);
                    if (strtod(exact, NULL) != real) snprintf(exact, sizeof exact, "%.16g", real);
                    if (strtod(exact, NULL) != real) snprintf(exact, sizeof exact, "%.17g", real);
                    text = exact;
                    n = strlen(exact);
                    // A zero below zero is another value for Convex.
                    if (ways && real == 0 && signbit(real)) { strcpy(exact, "-0.0"); n = 4; }
                    if (ways && !(real == 0 && signbit(real)) && (ways[i] == 2 || !r->flow || strchr(exact, 'e'))) {
                        for (int most = 15; most <= 17; most++) { snprintf(exact, sizeof exact, "%.*g", most, real); if (strtod(exact, NULL) == real) break; }
                        n = strlen(exact);
                    }
                } else if (ways && kind == SQLITE_FLOAT) { text = real < 0 ? "-Infinity" : "Infinity"; n = strlen(text); }
                const char *told = ways && kind == SQLITE_TEXT && sqlite3_stmt_isexplain(stmt->here) == 2 ? strstr(text, " VIRTUAL TABLE INDEX 0:") : NULL;
                if (told) {
                    // "SCAN o VIRTUAL TABLE INDEX 0:!USING INDEX by_status (status=?)" and then what only the engine reads.
                    const char *from = told + 23, *over = strchr(from, '\t'), *name = strchr(text, ' ');
                    bool found = *from == '!';
                    int most = over ? (int)(over - from) - found : 0;
                    char *line = sqlite3_mprintf("%s%.*s%s%.*s", found ? "SEARCH" : "SCAN", (int)(told - name), name, most ? " " : "", most, from + found);
                    result_value(r, line, strlen(line), false);
                    sqlite3_free(line);
                    continue;
                }
                if (ways && kind == SQLITE_INTEGER && (ways[i] == 1 || mark == LITE_YES)) { text = lite_whole(stmt, i) ? "true" : "false"; n = strlen(text); }
                bool plain = r->flow && !r->documents;
                if (!plain && kind == SQLITE_INTEGER && mark == LITE_BIG) { snprintf(exact, sizeof exact, "%lldn", (long long)lite_whole(stmt, i)); text = exact; n = strlen(exact); }
                if (kind == SQLITE_NULL && mark == LITE_ABSENT) { result_absent(r); continue; }
                if (!plain && kind == SQLITE_TEXT && mark == LITE_QUOTED) {
                    Buf quoted = { 0 };
                    json_text(&quoted, text, n);
                    result_value(r, quoted.data, quoted.len, false);
                    free(quoted.data);
                    continue;
                }
                // A number is one here whatever the column says.
                r->raw = r->flow && (kind == SQLITE_INTEGER || kind == SQLITE_FLOAT);
                result_value(r, text, n, kind == SQLITE_NULL);
            }
        }
    }
    // A count or a sum has no type in SQLite. With nothing but numbers in it, it is one everywhere a number counts.
    for (int i = 0; holds && i < columns; i++) if (!*r->types[i] && !r->places[i] && holds[i] && holds[i] < 4) { free(r->types[i]); r->types[i] = copy_text(holds[i] == 1 ? "integer" : "real"); }
    free(holds);
    free(ways);
    bool ok = rc == SQLITE_DONE;
    if (!ok) failure(db, r);
    r->affected = ok ? (lite_reads(stmt) ? r->rows : (uint64_t)(lite_changes(db) - before)) : 0;
    lite_finalize(stmt);
    return ok;
}

static bool quiet(Lite *db, Result *r, char *sql) {
    bool ok = sql && lite_exec(db, sql) == SQLITE_OK;
    if (!ok) failure(db, r);
    sqlite3_free(sql);
    return ok;
}

static int64_t ask_number(Lite *db, char *sql) {
    LiteStmt *stmt = NULL;
    int64_t n = 0;
    if (sql && lite_prepare(db, sql, &stmt, NULL) == SQLITE_OK && lite_step(stmt, 1) == SQLITE_ROW) n = lite_whole(stmt, 0);
    lite_finalize(stmt);
    sqlite3_free(sql);
    return n;
}

// The order SQLite's own documentation gives for changes that `alter table` cannot make. The new table is
// made under another name, filled, and put in the place of the old one with its indexes and triggers.
static bool rebuild(Lite *db, const Statement *st, Result *r) {
    const char *table = st->values[0], *made = st->values[1];
    char *names = NULL;
    LiteStmt *stmt = NULL;
    sqlite3_str *after = sqlite3_str_new(NULL);
    char *ask = sqlite3_mprintf("SELECT sql FROM sqlite_master WHERE tbl_name = %Q AND type IN ('index', 'trigger') AND sql IS NOT NULL ORDER BY type, rowid", table);
    bool ok = ask && lite_prepare(db, ask, &stmt, NULL) == SQLITE_OK;
    while (ok && lite_step(stmt, 1) == SQLITE_ROW) { size_t n; sqlite3_str_appendf(after, "%s;\n", lite_text(stmt, 0, &n)); }
    lite_finalize(stmt);
    sqlite3_free(ask);
    if (!ok) failure(db, r);
    int64_t next = ask_number(db, sqlite3_mprintf("SELECT seq FROM sqlite_sequence WHERE name = %Q", table));
    ok = ok && quiet(db, r, sqlite3_mprintf("%s", st->sql));
    if (ok) {
        // Columns that are worked out from others fill themselves.
        ask = sqlite3_mprintf("SELECT group_concat('\"' || replace(n.name, '\"', '\"\"') || '\"', ', ') FROM pragma_table_xinfo(%Q) n JOIN pragma_table_xinfo(%Q) o ON o.name = n.name WHERE n.hidden = 0", made, table);
        ok = ask && lite_prepare(db, ask, &stmt, NULL) == SQLITE_OK && lite_step(stmt, 1) == SQLITE_ROW;
        if (ok) { size_t n; names = sqlite3_mprintf("%s", lite_text(stmt, 0, &n)); }
        else failure(db, r);
        lite_finalize(stmt);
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
    lite_tell(db, "PRAGMA legacy_alter_table = ON");
    ok = ok && quiet(db, r, sqlite3_mprintf("ALTER TABLE \"%w\" RENAME TO \"%w\"", made, table));
    lite_tell(db, "PRAGMA legacy_alter_table = OFF");
    char *rest = sqlite3_str_finish(after);
    if (ok && rest) ok = quiet(db, r, sqlite3_mprintf("%s", rest));
    sqlite3_free(rest);
    if (ok && next) ok = quiet(db, r, sqlite3_mprintf("UPDATE sqlite_sequence SET seq = max(seq, %lld) WHERE name = %Q", (long long)next, table));
    sqlite3_free(names);
    return ok;
}

static void attempt(Session *s, Request *q, Result *r) {
    Lite *db = s->conn;
    bool read = (q->flags & BQL_READ_ONLY) != 0, whole = !read && (q->flags & BQL_ALL_OR_NOTHING);
    bool hand = (q->flags & BQL_HAND) != 0;
    if (!hand && !read && !lite_autocommit(db)) {
        result_fail(r, BQL_ERROR, "A transaction is open here. Commit it or roll it back first.");
        return;
    }
    lite_tell(db, "PRAGMA query_only = OFF");
    // Attaching would create a missing file, even while reading.
    lite_attach_limit(db, read ? 0 : 10);
    bool links = (q->flags & BQL_REBUILD) != 0;
    int64_t broken = links ? ask_number(db, sqlite3_mprintf("SELECT count(*) FROM pragma_foreign_key_check")) : 0;
    // This has no effect inside a transaction, so it comes first.
    if (links) lite_tell(db, "PRAGMA foreign_keys = OFF");
    if (whole && lite_exec(db, "BEGIN IMMEDIATE") != SQLITE_OK) {
        failure(db, r);
        if (links) lite_tell(db, "PRAGMA foreign_keys = ON");
        return;
    }
    bool ok = true;
    uint32_t i = 0;
    for (; i < q->statements && ok; i++) {
        // SQLite refuses every write while this is on. It is set again before each statement, in
        // case the one before turned it off.
        if (read) lite_tell(db, "PRAGMA query_only = ON");
        const Statement *st = &q->list[i];
        const char *no = read && !s->starting ? pragma_refuses(st->sql, s->agent) : NULL;
        if (no) { result_fail(r, BQL_ERROR, no); free(r->code); r->code = copy_text("reading"); ok = false; break; }
        // A statement that fails undoes itself here, and stopping one ends the whole transaction.
        bool ours = hand && lite_autocommit(db) && !controls(st->sql, 's');
        if (ours) lite_exec(db, "BEGIN");
        ok = links && st->params == 2 && sqlite3_strnicmp(st->sql, "create table", 12) == 0 ? rebuild(db, st, r) : lite_one(db, q, st, r);
        if (ours && !ok && !lite_autocommit(db)) lite_exec(db, "ROLLBACK");
        s->open = !whole && !lite_autocommit(db);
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
        if (ok && lite_exec(db, "COMMIT") != SQLITE_OK) {
            failure(db, r);
            ok = false;
        }
        if (!ok && !lite_autocommit(db)) lite_exec(db, "ROLLBACK");
    }
    if (links) lite_tell(db, "PRAGMA foreign_keys = ON");
}

static void sqlite_run(Session *s, Request *q, Result *r) {
    bool fresh = false;
    // A line that broke while nobody worked is made again.
    if (lite_lost(s->conn)) {
        sqlite_close(s);
        if (s->open) { result_undone(s, r); return; }
        if (!session_open(s, r)) return;
        fresh = true;
    }
    bool was = s->open;
    if (!(q->flags & BQL_READ_ONLY)) s->stage = 2;
    attempt(s, q, r);
    // Another file at the path is opened the next time.
    bool elsewhere = r->code && atoi(r->code) == SQLITE_READONLY_DBMOVED;
    // That is seen before anything is written, so nothing is in doubt.
    if (elsewhere) s->stage = 0;
    if (r->status != BQL_LOST || !(lite_lost(s->conn) || elsewhere)) return;
    sqlite_close(s);
    if (was) { result_undone(s, r); return; }
    s->open = false;
    // Reading again is always safe, writing is not.
    if (fresh || s->cancelled || !(q->flags & BQL_READ_ONLY)) return;
    r->status = BQL_OK;
    free(r->error);
    r->error = NULL;
    if (session_open(s, r)) attempt(s, q, r);
}

// ---- rows from a file

// The statements that put a row in, look whether its key is there, and change the row that has it.
typedef struct { LiteStmt *put, *known, *change; } SqliteLoad;

static void sqlite_forget(Load *l) {
    SqliteLoad *own = l->own;
    if (!own) return;
    lite_finalize(own->put);
    lite_finalize(own->known);
    lite_finalize(own->change);
    free(own);
    l->own = NULL;
}

static bool sqlite_no_load(Session *s, Load *l, Result *r) {
    failure(s->conn, r);
    sqlite_forget(l);
    lite_exec(s->conn, "ROLLBACK");
    lite_tell(s->conn, "PRAGMA foreign_keys = ON");
    return false;
}

static bool sqlite_load_begin(Session *s, Load *l, Result *r) {
    Lite *db = s->conn;
    if (!lite_autocommit(db)) {
        result_fail(r, BQL_ERROR, "A transaction is open here. Commit it or roll it back first.");
        return false;
    }
    lite_tell(db, "PRAGMA query_only = OFF");
    // A new table may point at one that is made after it. Whoever makes several looks at the links at the end.
    if (*l->before) lite_tell(db, "PRAGMA foreign_keys = OFF");
    if (lite_exec(db, "BEGIN IMMEDIATE") != SQLITE_OK || (*l->before && lite_exec(db, l->before) != SQLITE_OK)) {
        failure(db, r);
        if (!lite_autocommit(db)) lite_exec(db, "ROLLBACK");
        lite_tell(db, "PRAGMA foreign_keys = ON");
        return false;
    }
    SqliteLoad *own = calloc(1, sizeof *own);
    if (!own) abort();
    l->own = own;
    if (l->there == THERE_COUNT) {
        load_make_waiting(l, &l->other);
        buf_add(&l->other, "", 1);
        if (lite_exec(db, l->other.data) != SQLITE_OK) return sqlite_no_load(s, l, r);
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
        bool good = lite_prepare(db, ask.data, &own->known, NULL) == SQLITE_OK;
        ask.len = 0;
        if (good && l->there == THERE_PUT && load_each(l, &set, OTHERS, ", ", "@ = ?#")) {
            buf_say(&ask, "UPDATE ");
            buf_say(&ask, l->table);
            buf_say(&ask, " SET ");
            buf_add(&ask, set.data, set.len);
            buf_say(&ask, " WHERE ");
            load_each(l, &ask, KEYS, " AND ", "@ = ?#");
            buf_add(&ask, "", 1);
            good = lite_prepare(db, ask.data, &own->change, NULL) == SQLITE_OK;
        }
        free(ask.data);
        free(set.data);
        if (!good) return sqlite_no_load(s, l, r);
    }
    buf_add(&l->other, "", 1);
    if (lite_prepare(db, l->other.data, &own->put, NULL) != SQLITE_OK) return sqlite_no_load(s, l, r);
    return true;
}

static LiteCell cell_of(int as, const char *p, uint64_t n, int kind) {
    LiteCell c = { .kind = as == 0 ? SQLITE_NULL : as == 2 ? SQLITE_BLOB : SQLITE_TEXT, .text = p, .len = (uint32_t)n };
    if (as > 2) {
        // A number is one here, even in a column that says nothing about what it holds.
        char small[64], *end;
        bool whole = n < sizeof small && !memchr(p, '.', n) && !memchr(p, 'e', n) && !memchr(p, 'E', n);
        snprintf(small, sizeof small, "%.*s", (int)(n < 63 ? n : 63), p);
        errno = 0;
        long long v = whole ? strtoll(small, &end, 10) : 0;
        double real = whole && !errno ? 0 : strtod(small, &end);
        // Digits that a number cannot keep stay a text rather than being lost.
        if (whole && !errno) { c.kind = SQLITE_INTEGER; c.whole = v; }
        else if (n < sizeof small && (kind == KIND_REAL || (n <= 16 && isfinite(real)))) { c.kind = SQLITE_FLOAT; c.real = real; }
    }
    return c;
}

static void sqlite_bind_one(LiteStmt *stmt, int at, LiteCell c) {
    if (c.kind == SQLITE_NULL) lite_bind_null(stmt, at);
    else if (c.kind == SQLITE_BLOB) lite_bind_blob(stmt, at, c.text, c.len);
    else if (c.kind == SQLITE_INTEGER) lite_bind_whole(stmt, at, c.whole);
    else if (c.kind == SQLITE_FLOAT) lite_bind_real(stmt, at, c.real);
    else lite_bind_text(stmt, at, c.text, c.len);
}

// Values that a statement has no place for are refused by SQLite itself, and nothing else happens.
static void sqlite_bind_row(LiteStmt *stmt, const Load *l, const char *p, bool keys) {
    for (uint32_t i = 0; i < l->count; i++) {
        uint64_t n;
        int as = *p++;
        memcpy(&n, p, 8);
        p += 8;
        if (!keys || l->targets[i].key) sqlite_bind_one(stmt, (int)i + 1, cell_of(as, p, n, l->targets[i].kind));
        p += n;
    }
}

// Only some errors are about the row. After the others nothing can go on.
static bool of_the_row(int rc) { int why = rc & 255; return why == SQLITE_CONSTRAINT || why == SQLITE_MISMATCH || why == SQLITE_TOOBIG; }

// Far away every step would be a journey, so all rows of a load travel together.
static bool sqlite_far_send(Lite *db, Load *l, Result *r) {
    SqliteLoad *own = l->own;
    LiteCell *cells = calloc((size_t)l->count * l->many + 1, sizeof *cells);
    bool *keys = calloc(l->count + 1u, sizeof *keys);
    if (!cells || !keys) abort();
    for (uint32_t i = 0; i < l->count; i++) keys[i] = l->targets[i].key;
    for (uint32_t y = 0; y < l->many; y++) {
        const char *p = l->rows.data + l->starts[l->from + y];
        for (uint32_t i = 0; i < l->count; i++) {
            uint64_t n;
            int as = *p++;
            memcpy(&n, p, 8);
            p += 8;
            cells[(size_t)y * l->count + i] = cell_of(as, p, n, l->targets[i].kind);
            p += n;
        }
    }
    uint64_t fresh;
    uint32_t done = lite_many(db, own->put, own->known, own->change, cells, keys, l->count, l->many, &fresh);
    free(cells);
    free(keys);
    if (done < l->many) {
        failure(db, r);
        l->done = done;
        l->fault = 0;
        l->fatal = !of_the_row(lite_errcode(db));
        return false;
    }
    l->fresh += fresh;
    return true;
}

static bool sqlite_load_send(Session *s, Load *l, Result *r) {
    Lite *db = s->conn;
    SqliteLoad *own = l->own;
    if (db->there) return sqlite_far_send(db, l, r);
    for (uint32_t y = 0; y < l->many; y++) {
        const char *row = l->rows.data + l->starts[l->from + y];
        LiteStmt *stmt = own->put;
        bool there = false;
        if (own->known) {
            sqlite_bind_row(own->known, l, row, true);
            there = lite_step(own->known, 1) == SQLITE_ROW;
            lite_reset(own->known);
            // Without a statement for it, a row that is there stays as it is.
            if (there) stmt = own->change;
            if (!stmt) continue;
        }
        sqlite_bind_row(stmt, l, row, false);
        int rc = lite_step(stmt, 1);
        if (rc != SQLITE_DONE) {
            failure(db, r);
            int why = lite_errcode(db);
            lite_reset(stmt);
            l->done = y;
            l->fault = 0;
            l->fatal = !of_the_row(why);
            return false;
        }
        lite_reset(stmt);
        l->fresh += own->known && !there;
    }
    return true;
}

static bool sqlite_load_end(Session *s, Load *l, Result *r, bool keep) {
    Lite *db = s->conn;
    sqlite_forget(l);
    if (keep && lite_exec(db, "COMMIT") != SQLITE_OK) {
        failure(db, r);
        keep = false;
    }
    if (!keep && !lite_autocommit(db)) lite_exec(db, "ROLLBACK");
    lite_tell(db, "PRAGMA foreign_keys = ON");
    return keep;
}

static bool sqlite_statement(Session *s, Request *q, const Statement *st, Result *r) { return lite_one(s->conn, q, st, r); }

static bool sqlite_is_far(const Session *s) { return s->conn && ((Lite *)s->conn)->there; }

static bool sqlite_together(Session *s, const char *all, uint32_t count, uint32_t *done, Result *r) {
    *done = lite_together(s->conn, all, count);
    if (*done == count && lite_errcode(s->conn) == SQLITE_OK) return true;
    failure(s->conn, r);
    return false;
}

const Loader sqlite_loader = { 4 << 20, 50000, sqlite_load_begin, sqlite_load_send, sqlite_load_end, sqlite_statement, NULL, sqlite_is_far, sqlite_together };

const Engine sqlite_engine = { sqlite_open, sqlite_run, sqlite_close, sqlite_cancel, sqlite_cut, .loader = &sqlite_loader, .speaks = 's', .title = "SQLite" };
