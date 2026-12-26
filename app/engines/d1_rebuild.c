// Changes a table in the ways that `alter table` cannot. A new table is filled and put in the place of the old one, in one
// batch that happens as a whole or not at all.
#include "d1.h"

#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// The new table by itself, in a private database without rows, since its columns have to be known before anything is sent.
static sqlite3 *planned(const char *sql) {
    sqlite3 *db = NULL;
    if (sqlite3_open(":memory:", &db) == SQLITE_OK && sqlite3_exec(db, sql, NULL, NULL, NULL) == SQLITE_OK) return db;
    sqlite3_close(db);
    return NULL;
}

static bool has(sqlite3 *db, char *ask) {
    sqlite3_stmt *stmt = NULL;
    bool found = ask && sqlite3_prepare_v2(db, ask, -1, &stmt, NULL) == SQLITE_OK && sqlite3_step(stmt) == SQLITE_ROW;
    sqlite3_finalize(stmt);
    sqlite3_free(ask);
    return found;
}

static bool add(D1Batch *b, Result *r, char *sql) {
    if (!sql) abort();
    bool ok = d1_add_sql(b, sql, r);
    sqlite3_free(sql);
    return ok;
}

// One value of an answer that is still in memory, as text that the caller frees.
static char *value_at(const Result *r, uint64_t row, uint32_t column) {
    size_t len;
    const char *text = result_cell(r, row, column, &len);
    char *out = malloc(len + 1);
    if (!out) abort();
    memcpy(out, text ? text : "", text ? len : 0);
    out[text ? len : 0] = 0;
    return out;
}

static bool rebuild_one(Session *s, const Request *q, uint32_t at, D1Batch *b, Result *r) {
    const char *table = q->list[at].values[0], *made = q->list[at].values[1];
    sqlite3 *plan = table && made ? planned(q->list[at].sql) : NULL;
    if (!plan) return d1_fail(r, BQL_ERROR, "", "Check the new table definition before rebuilding it.");
    // Cloudflare cannot turn links off, so taking the old table away also takes the rows that go with it.
    static const char linked[] = "Dropping this table could change linked rows. Remove the delete rules before rebuilding it.";
    if (has(plan, sqlite3_mprintf("SELECT 1 FROM pragma_foreign_key_list(%Q) WHERE \"table\" = %Q COLLATE NOCASE AND on_delete <> 'NO ACTION'", made, table))) {
        sqlite3_close(plan);
        return d1_fail(r, BQL_ERROR, "", linked);
    }
    Statement ask = { .sql =
        "SELECT 'column', name, '' FROM pragma_table_xinfo(?1) WHERE hidden = 0 "
        "UNION ALL SELECT type, name, sql FROM sqlite_schema WHERE tbl_name = ?1 AND type IN ('index', 'trigger') AND sql IS NOT NULL "
        "UNION ALL SELECT 'linked', m.name, '' FROM sqlite_schema m JOIN pragma_foreign_key_list(m.name) f "
        "WHERE m.type = 'table' AND m.name NOT LIKE '^_cf^_%' ESCAPE '^' AND f.\"table\" = ?1 COLLATE NOCASE AND f.on_delete <> 'NO ACTION' "
        "UNION ALL SELECT 'counter', '', '' FROM sqlite_schema WHERE name = 'sqlite_sequence'",
        .params = 1, .values = &table, .expected = -1 };
    Result *now = result_new();
    bool ok = d1_ask(s, &ask, now) || d1_fail(r, now->status, now->code, now->error), counts = false;
    sqlite3_str *list = sqlite3_str_new(NULL);
    D1Batch after = { 0 };
    for (uint64_t row = 0; ok && row < now->rows; row++) {
        char *kind = value_at(now, row, 0), *name = value_at(now, row, 1), *sql = value_at(now, row, 2);
        if (!strcmp(kind, "counter")) counts = true;
        else if (!strcmp(kind, "column")) {
            // Columns that are worked out from others fill themselves.
            if (has(plan, sqlite3_mprintf("SELECT 1 FROM pragma_table_xinfo(%Q) WHERE hidden = 0 AND name = %Q COLLATE NOCASE", made, name)))
                sqlite3_str_appendf(list, "%s\"%w\"", sqlite3_str_length(list) ? ", " : "", name);
        } else if (!strcmp(kind, "linked")) ok = d1_dropped_earlier(q, at, "table", name) || d1_fail(r, BQL_ERROR, "", linked);
        else if (!d1_dropped_earlier(q, at, kind, name)) ok = d1_add_sql(&after, sql, r);
        free(kind); free(name); free(sql);
    }
    result_drop(now);
    sqlite3_close(plan);
    char *names = sqlite3_str_finish(list);
    if (ok && !names) ok = d1_fail(r, BQL_ERROR, "", "Keep at least one column from the old table.");
    // The number that the next row gets is kept while both tables are there.
    ok = ok && d1_add_sql(b, q->list[at].sql, r)
        && add(b, r, sqlite3_mprintf("INSERT INTO \"%w\" (%s) SELECT %s FROM \"%w\"", made, names, names, table))
        && add(b, r, sqlite3_mprintf("SELECT CASE WHEN (SELECT count(*) FROM \"%w\") <> (SELECT count(*) FROM \"%w\") THEN json_extract('{}', 'bql_rebuild_rows') END", made, table))
        && (!counts || add(b, r, sqlite3_mprintf("UPDATE sqlite_sequence SET seq = max(seq, coalesce((SELECT seq FROM sqlite_sequence WHERE name = %Q), 0)) WHERE name = %Q", table, made)))
        && add(b, r, sqlite3_mprintf("DROP TABLE \"%w\"", table))
        && add(b, r, sqlite3_mprintf("ALTER TABLE \"%w\" RENAME TO \"%w\"", made, table));
    if (ok) d1_join(b, &after);
    d1_drop(&after);
    sqlite3_free(names);
    return ok;
}

bool d1_rebuild(Session *s, Request *q, Result *r) {
    Result *before = result_new();
    uint64_t broken = 0;
    bool ok = d1_ask(s, &(Statement){ .sql = "SELECT count(*) FROM pragma_foreign_key_check", .expected = -1 }, before) || d1_fail(r, before->status, before->code, before->error);
    if (ok) result_number(before, &broken);
    result_drop(before);
    D1Batch b = { 0 };
    // Views and triggers that use the table would stop the renaming otherwise, because it is gone right then.
    ok = ok && d1_add_sql(&b, "PRAGMA defer_foreign_keys = ON", r) && d1_add_sql(&b, "PRAGMA legacy_alter_table = ON", r);
    for (uint32_t i = 0; ok && i < q->statements; i++) {
        r->failed_at = i;
        const Statement *st = &q->list[i];
        ok = st->params == 2 && !strncasecmp(st->sql, "create table", 12) ? rebuild_one(s, q, i, &b, r) : d1_add(&b, st, i, false, r);
    }
    // Rows that pointed at nothing before may go on doing so. New ones take everything back.
    ok = ok && d1_add_sql(&b, "PRAGMA legacy_alter_table = OFF", r)
        && add(&b, r, sqlite3_mprintf("SELECT CASE WHEN (SELECT count(*) FROM pragma_foreign_key_check) > %llu THEN json_extract('{}', 'bql_rebuild_links') END", (unsigned long long)broken))
        && d1_add_sql(&b, "PRAGMA defer_foreign_keys = OFF", r);
    if (ok) {
        r->failed_at = 0;
        ok = d1_send(s, &b, NULL, 0, false, r);
    }
    d1_drop(&b);
    return ok;
}
