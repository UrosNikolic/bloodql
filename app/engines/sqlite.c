#include "engine.h"

#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool sqlite_open(Session *s, Result *r) {
    sqlite3 *db = NULL;
    // A missing file is an error. Opening must never create one.
    int rc = sqlite3_open_v2(s->target, &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_NOMUTEX | SQLITE_OPEN_URI, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_exec(db, "SELECT count(*) FROM sqlite_master", NULL, NULL, NULL);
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
        if (st->values[i]) sqlite3_bind_text(stmt, (int)i + 1, st->values[i], -1, SQLITE_STATIC);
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
            if (kind == SQLITE_BLOB) {
                // Shown the way it is written in SQL, since raw bytes are not text.
                const unsigned char *data = sqlite3_column_blob(stmt, i);
                int n = sqlite3_column_bytes(stmt, i);
                char *hex = malloc((size_t)n * 2 + 4);
                if (!hex) abort();
                hex[0] = 'x'; hex[1] = '\'';
                for (int k = 0; k < n; k++) snprintf(hex + 2 + k * 2, 3, "%02x", data[k]);
                hex[2 + n * 2] = '\'';
                result_value(r, hex, (size_t)n * 2 + 3, false);
                free(hex);
            } else {
                const char *text = (const char *)sqlite3_column_text(stmt, i);
                result_value(r, text, (size_t)sqlite3_column_bytes(stmt, i), kind == SQLITE_NULL);
            }
        }
    }
    bool ok = rc == SQLITE_DONE;
    if (!ok) failure(db, r);
    r->affected = ok ? (sqlite3_stmt_readonly(stmt) ? r->rows : (uint64_t)(sqlite3_total_changes64(db) - before)) : 0;
    sqlite3_finalize(stmt);
    return ok;
}

static void sqlite_run(Session *s, Request *q, Result *r) {
    sqlite3 *db = s->conn;
    bool read = (q->flags & BQL_READ_ONLY) != 0, whole = !read && (q->flags & BQL_ALL_OR_NOTHING);
    sqlite3_exec(db, "PRAGMA query_only = OFF", NULL, NULL, NULL);
    // Attaching would create a missing file, even while reading.
    sqlite3_limit(db, SQLITE_LIMIT_ATTACHED, read ? 0 : 10);
    if (whole && sqlite3_exec(db, "BEGIN IMMEDIATE", NULL, NULL, NULL) != SQLITE_OK) {
        failure(db, r);
        return;
    }
    bool ok = true;
    uint32_t i = 0;
    for (; i < q->statements && ok; i++) {
        // SQLite refuses every write while this is on. It is set again before each statement, in
        // case the one before turned it off.
        if (read) sqlite3_exec(db, "PRAGMA query_only = ON", NULL, NULL, NULL);
        ok = one(db, q, &q->list[i], r);
        if (ok && q->list[i].expected >= 0 && r->affected != (uint64_t)q->list[i].expected) {
            char text[160];
            snprintf(text, sizeof text, "This would have changed %llu rows instead of %lld, so nothing was changed. The row may have been changed or deleted by someone else.",
                     (unsigned long long)r->affected, (long long)q->list[i].expected);
            result_fail(r, BQL_ERROR, text);
            free(r->code);
            r->code = copy_text("conflict");
            ok = false;
        }
        if (!ok) break;
    }
    r->failed_at = ok ? 0 : i;
    if (whole) {
        if (ok && sqlite3_exec(db, "COMMIT", NULL, NULL, NULL) != SQLITE_OK) {
            failure(db, r);
            ok = false;
        }
        if (!ok && !sqlite3_get_autocommit(db)) sqlite3_exec(db, "ROLLBACK", NULL, NULL, NULL);
    }
}

const Engine sqlite_engine = { sqlite_open, sqlite_run, sqlite_close, sqlite_cancel };
