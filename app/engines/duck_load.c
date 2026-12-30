// Rows from a file into DuckDB. A statement that fails there ends its whole transaction, and there is no way back to a point
// before it. So rows first wait as text in a table of ours, and questions that cannot fail find those that would not fit.
#include "cross.h"
#include "duck.h"
#include "load.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// Our two tables, with rows as text and as values, and the column with the number of a row in them.
#define TEXTS "temp.main.\"bloodql texts\""
#define ROWS "temp.main.bloodql_rows"
#define NR "\"bloodql nr\""

// How many rows DuckDB takes in one piece.
enum { PIECE = 2048 };

// A row that does not fit, by its number, with the column when it is about one, or -1.
typedef struct { uint64_t nr; int64_t column; char *value; const char *why; } Fault;

// What the table asks of its rows. `finds` is behind a WHERE and true for a row that breaks it, and `twice` names the
// columns of a key, for rows of the file that have the same one.
typedef struct { char *finds, *twice, *why; } Rule;

typedef struct {
    void *appender, *piece;
    // Which rows were looked at last, the number of the first one of them, and the number of the next one.
    uint64_t batch, first, next;
    Fault *faults;
    uint32_t count, room, at;
    Rule *rules;
    uint32_t rule_count;
    char *why;
    // The rows stay in ROWS until all of them are there.
    bool waits;
} Own;

static bool begins(const char *type, const char *with) { return strncasecmp(type, with, strlen(with)) == 0; }
static bool plain(const Target *t) { return t->kind == KIND_BYTES || begins(t->type, "varchar") || begins(t->type, "text") || begins(t->type, "char") || begins(t->type, "string"); }
static bool nested(const Target *t) { return t->kind == KIND_NESTED; }
static char *whole(Buf *b) { buf_add(b, "", 1); return b->data; }

// Runs one statement and lets go of its text.
static bool say(Session *s, Buf *sql, Result *r) {
    Duck *d = s->conn;
    DuckResult said;
    bool ok = !duckdb_query(d->con, whole(sql), &said);
    if (!ok) duck_failure(r, duckdb_result_error(&said), NULL);
    duckdb_destroy_result(&said);
    free(sql->data);
    *sql = (Buf){ 0 };
    return ok;
}

static bool tell(Session *s, const char *sql, Result *r) { Buf own = { 0 }; buf_say(&own, sql); return say(s, &own, r); }

// Asks for a few texts, and gives every row of them to `each`. What is empty comes as a null pointer.
enum { CELLS = 6 };
static bool ask(Load *l, Buf *sql, Result *r, void (*each)(Load *l, char **cells)) {
    Duck *d = l->s->conn;
    DuckResult said;
    bool ok = !duckdb_query(d->con, whole(sql), &said);
    if (!ok) duck_failure(r, duckdb_result_error(&said), NULL);
    free(sql->data);
    *sql = (Buf){ 0 };
    uint64_t columns = ok ? duckdb_column_count(&said) : 0;
    Shape shapes[CELLS] = { 0 };
    if (columns > CELLS) abort();
    for (uint64_t i = 0; i < columns; i++) shape_of(&shapes[i], duckdb_column_logical_type(&said, i));
    for (void *piece; ok && (piece = duckdb_fetch_chunk(said));) {
        for (uint64_t i = 0; i < columns; i++) shape_look(&shapes[i], duckdb_data_chunk_get_vector(piece, i));
        for (uint64_t row = 0, n = duckdb_data_chunk_get_size(piece); row < n; row++) {
            char *cells[CELLS] = { 0 };
            for (uint64_t i = 0; i < columns; i++) {
                if (shape_null(&shapes[i], row)) continue;
                Buf text = { 0 };
                shape_text(&shapes[i], row, true, &text);
                cells[i] = whole(&text);
            }
            each(l, cells);
            for (uint64_t i = 0; i < columns; i++) free(cells[i]);
        }
        duckdb_destroy_data_chunk(&piece);
    }
    for (uint64_t i = 0; i < columns; i++) shape_free(&shapes[i]);
    duckdb_destroy_result(&said);
    return ok;
}

static void in_quotes(Buf *out, const char *p, size_t n) {
    buf_say(out, "'");
    for (size_t i = 0; i < n; i++) { if (p[i] == '\'') buf_say(out, "'"); buf_add(out, p + i, 1); }
    buf_say(out, "'");
}

static void number_in(Buf *out, uint64_t n) { char text[24]; buf_add(out, text, (size_t)snprintf(text, sizeof text, "%llu", (unsigned long long)n)); }

// ---- values

// The value of a column out of its text, or nothing when the text does not fit. A nested one is written the way JSON does it,
// or the way DuckDB does, as in a CSV that it wrote.
static void value_of(Buf *out, const Target *t, uint32_t i) {
    char c[24];
    snprintf(c, sizeof c, "c%u", i + 1);
    if (plain(t)) { buf_say(out, c); return; }
    if (nested(t)) {
        const char *const parts[] = { "CASE WHEN json_valid(", c, ") THEN TRY_CAST(TRY_CAST(", c, " AS json) AS ", t->type, ") ELSE TRY_CAST(", c, " AS ", t->type, ") END", NULL };
        for (size_t k = 0; parts[k]; k++) buf_say(out, parts[k]);
        return;
    }
    const char *const parts[] = { "TRY_CAST(", c, " AS ", t->type, ")", NULL };
    for (size_t k = 0; parts[k]; k++) buf_say(out, parts[k]);
}

// True for a text that is no value of the column. DuckDB leaves out what it cannot read inside of a list without a word, so
// what is in there is counted on both sides.
static void not_a_value(Buf *out, const Target *t, uint32_t i) {
    char c[24];
    snprintf(c, sizeof c, "c%u", i + 1);
    buf_say(out, c);
    buf_say(out, " IS NOT NULL AND ((");
    value_of(out, t, i);
    buf_say(out, ") IS NULL");
    if (nested(t)) {
        static const char leaves[] = "(SELECT count(*) FROM json_tree(";
        static const char there[] = ") AS j WHERE j.atom IS NOT NULL AND j.type <> 'NULL')";
        buf_say(out, " OR json_valid(");
        buf_say(out, c);
        buf_say(out, ") AND ");
        buf_say(out, leaves);
        buf_say(out, "TRY_CAST(");
        buf_say(out, c);
        buf_say(out, " AS json)");
        buf_say(out, there);
        buf_say(out, " <> ");
        buf_say(out, leaves);
        buf_say(out, "to_json(");
        value_of(out, t, i);
        buf_say(out, ")");
        buf_say(out, there);
    }
    buf_say(out, ")");
}

// `SELECT` with every value under the name of its column, and the number of the row when it is asked for.
static void values_out(const Load *l, Buf *out, bool numbered) {
    buf_say(out, "SELECT ");
    for (uint32_t i = 0; i < l->count; i++) {
        if (i) buf_say(out, ", ");
        value_of(out, &l->targets[i], i);
        buf_say(out, " AS ");
        buf_say(out, l->targets[i].name);
    }
    if (numbered) buf_say(out, ", " NR);
    buf_say(out, " FROM " TEXTS);
}

// ---- what the table asks of its rows

// The parts of `"a b"."T"`, as a list of texts in SQL. The last one is the name of the table and goes to `name`.
static void path_parts(const char *path, Buf *list, Buf *name) {
    Buf part = { 0 };
    bool quoted = false;
    uint32_t many = 0;
    buf_say(list, "[");
    for (const char *p = path;; p++) {
        if (*p == '"') { if (quoted && p[1] == '"') { buf_say(&part, "\""); p++; } else quoted = !quoted; continue; }
        if (*p && (*p != '.' || quoted)) { buf_add(&part, p, 1); continue; }
        if (!*p) { in_quotes(name, part.data ? part.data : "", part.len); break; }
        if (many++) buf_say(list, ", ");
        in_quotes(list, part.data ? part.data : "", part.len);
        part.len = 0;
    }
    if (!many) buf_say(list, "'main'");
    buf_say(list, "]");
    free(part.data);
}

static void rule_is(Load *l, char **cells) {
    Own *own = l->own;
    const char *kind = cells[0], *finds = cells[1], *twice = cells[2], *names = cells[3];
    if (!kind || !finds) return;
    Buf why = { 0 };
    if (!strcmp(kind, "CHECK")) { buf_say(&why, "The table only takes rows with "); buf_say(&why, names ? names : ""); }
    else if (twice) { buf_say(&why, "There is already a row with this "); buf_say(&why, names ? names : "key"); }
    else { buf_say(&why, "There is no row for this "); buf_say(&why, names ? names : "link"); buf_say(&why, " in "); buf_say(&why, cells[4] ? cells[4] : "the other table"); }
    buf_say(&why, ".");
    own->rules = realloc(own->rules, (own->rule_count + 1) * sizeof *own->rules);
    if (!own->rules) abort();
    own->rules[own->rule_count++] = (Rule){ copy_text(finds), twice ? copy_text(twice) : NULL, whole(&why) };
}

// Reads the rules of the table, those that only need columns which the file fills. What is left over is for DuckDB itself,
// and then its first word against a row ends the import.
static bool read_rules(Load *l, Result *r) {
    Buf sql = { 0 }, parts = { 0 }, name = { 0 }, prefix = { 0 };
    path_parts(l->table, &parts, &name);
    // Links only go to tables beside this one.
    const char *dot = NULL;
    bool quoted = false;
    for (const char *p = l->table; *p; p++) if (*p == '"') quoted = !quoted; else if (*p == '.' && !quoted) dot = p;
    in_quotes(&prefix, l->table, dot ? (size_t)(dot + 1 - l->table) : 0);
    whole(&parts); whole(&name); whole(&prefix);
    buf_say(&sql, "WITH RECURSIVE space(id, base, parts) AS (SELECT oid, database_name, CASE WHEN database_name = current_database() THEN [schema_name] ELSE [database_name, schema_name] END "
                  "FROM duckdb_schemas() WHERE parent_schema_oid IS NULL UNION ALL SELECT s.oid, base, list_append(space.parts, s.schema_name) FROM space JOIN duckdb_schemas() s "
                  "ON s.database_name = base AND s.parent_schema_oid = id), "
                  "goes AS (SELECT t.table_oid AS id, t.database_name AS base FROM duckdb_tables() t JOIN space ON space.id = t.schema_oid AND space.base = t.database_name WHERE t.table_name = ");
    buf_say(&sql, name.data);
    buf_say(&sql, " AND space.parts = ");
    buf_say(&sql, parts.data);
    buf_say(&sql, "), rules AS (SELECT constraint_type AS kind, constraint_column_names AS names, expression, referenced_table AS there, referenced_column_names AS others "
                  "FROM duckdb_constraints() c JOIN goes ON goes.id = c.table_oid AND goes.base = c.database_name WHERE constraint_type <> 'NOT NULL' AND list_has_all([");
    for (uint32_t i = 0; i < l->count; i++) { if (i) buf_say(&sql, ", "); in_quotes(&sql, l->targets[i].plain, strlen(l->targets[i].plain)); }
    buf_say(&sql, "]::varchar[], constraint_column_names)), "
                  "words AS (SELECT *, ['\"' || replace(x, '\"', '\"\"') || '\"' FOR x IN names] AS q, ['\"' || replace(x, '\"', '\"\"') || '\"' FOR x IN others] AS o FROM rules) "
                  "SELECT kind, CASE kind WHEN 'CHECK' THEN 'NOT (' || expression || ')' WHEN 'FOREIGN KEY' THEN ");
    // Of a link to the table itself DuckDB asks more than can be told from here.
    buf_say(&sql, "CASE WHEN there <> ");
    buf_say(&sql, name.data);
    buf_say(&sql, " THEN array_to_string(['n.' || x || ' IS NOT NULL' FOR x IN q], ' AND ') || ' AND NOT EXISTS (SELECT 1 FROM ' || ");
    buf_say(&sql, prefix.data);
    buf_say(&sql, " || '\"' || replace(there, '\"', '\"\"') || '\" b WHERE ' || array_to_string(['b.' || o[i] || ' = n.' || q[i] FOR i IN range(1, len(q) + 1)], ' AND ') || ')' END "
                  "ELSE 'EXISTS (SELECT 1 FROM ' || ");
    in_quotes(&sql, l->table, strlen(l->table));
    buf_say(&sql, " || ' b WHERE ' || array_to_string(['b.' || x || ' = n.' || x FOR x IN q], ' AND ') || ')' END, "
                  "CASE WHEN kind IN ('PRIMARY KEY', 'UNIQUE') THEN array_to_string(q, ', ') END, CASE kind WHEN 'CHECK' THEN expression ELSE array_to_string(names, ' and ') END, there FROM words");
    free(parts.data);
    free(name.data);
    free(prefix.data);
    return ask(l, &sql, r, rule_is);
}

// ---- looking at rows

static void add_fault(Load *l, uint64_t nr, int64_t column, char *value, const char *why) {
    Own *own = l->own;
    if (own->count == own->room) {
        own->room = own->room ? own->room * 2 : 64;
        own->faults = realloc(own->faults, own->room * sizeof *own->faults);
        if (!own->faults) abort();
    }
    own->faults[own->count++] = (Fault){ nr, column, value, why };
}

static void misfit_is(Load *l, char **cells) {
    char *value = cells[2];
    cells[2] = NULL;
    add_fault(l, strtoull(cells[0], NULL, 10), strtoll(cells[1], NULL, 10), value, NULL);
}

static void breaks_is(Load *l, char **cells) {
    const Own *own = l->own;
    add_fault(l, strtoull(cells[0], NULL, 10), -1, NULL, own->why);
}

static int by_number(const void *a, const void *b) {
    const Fault *x = a, *y = b;
    return x->nr < y->nr ? -1 : x->nr > y->nr;
}

static void forget_faults(Own *own) {
    for (uint32_t i = 0; i < own->count; i++) free(own->faults[i].value);
    own->count = own->at = 0;
}

// Brings the rows that are held to DuckDB, as text.
static bool bring(Session *s, Load *l, Result *r) {
    Own *own = l->own;
    Duck *d = s->conn;
    Buf sql = { 0 };
    buf_say(&sql, "CREATE OR REPLACE TEMP TABLE \"bloodql texts\" (");
    for (uint32_t i = 0; i < l->count; i++) {
        char column[40];
        snprintf(column, sizeof column, "c%u %s, ", i + 1, l->targets[i].kind == KIND_BYTES ? "blob" : "varchar");
        buf_say(&sql, column);
    }
    buf_say(&sql, NR " bigint)");
    if (!say(s, &sql, r)) return false;
    void *appender = NULL;
    if (duckdb_appender_create_ext(d->con, "temp", "main", "bloodql texts", &appender)) {
        duck_failure(r, appender ? duckdb_appender_error(appender) : NULL, NULL);
        duckdb_appender_destroy(&appender);
        return false;
    }
    if (!own->piece) {
        void **types = calloc(l->count + 1, sizeof *types);
        if (!types) abort();
        for (uint32_t i = 0; i < l->count; i++) types[i] = duckdb_create_logical_type(l->targets[i].kind == KIND_BYTES ? DUCK_BLOB : DUCK_VARCHAR);
        types[l->count] = duckdb_create_logical_type(DUCK_BIGINT);
        own->piece = duckdb_create_data_chunk(types, l->count + 1);
        for (uint32_t i = 0; i <= l->count; i++) duckdb_destroy_logical_type(&types[i]);
        free(types);
    }
    bool ok = true;
    for (uint32_t at = 0; ok && at < l->held && !s->cancelled;) {
        duckdb_data_chunk_reset(own->piece);
        uint32_t n = l->held - at < PIECE ? l->held - at : PIECE;
        int64_t *numbers = duckdb_vector_get_data(duckdb_data_chunk_get_vector(own->piece, l->count));
        for (uint32_t row = 0; row < n; row++) {
            const char *p = l->rows.data + l->starts[at + row];
            numbers[row] = (int64_t)(own->first + at + row);
            for (uint32_t i = 0; i < l->count; i++) {
                int as = *p++;
                uint64_t size;
                memcpy(&size, p, 8);
                p += 8;
                void *vector = duckdb_data_chunk_get_vector(own->piece, i);
                if (as == LOAD_NULL) {
                    duckdb_vector_ensure_validity_writable(vector);
                    duckdb_validity_set_row_invalid(duckdb_vector_get_validity(vector), row);
                } else duckdb_vector_assign_string_element_len(vector, row, p, size);
                p += size;
            }
        }
        duckdb_data_chunk_set_size(own->piece, n);
        ok = !duckdb_append_data_chunk(appender, own->piece);
        at += n;
    }
    if (!ok || duckdb_appender_close(appender)) { duck_failure(r, duckdb_appender_error(appender), NULL); ok = false; }
    duckdb_appender_destroy(&appender);
    return ok;
}

// Takes those rows out again that were just found, so that no rule meets them.
static bool without_faults(Session *s, Load *l, uint32_t from, bool values, Result *r) {
    Own *own = l->own;
    if (own->count == from) return true;
    Buf sql = { 0 };
    buf_say(&sql, values ? "DELETE FROM " ROWS " WHERE " NR " IN (" : "DELETE FROM " TEXTS " WHERE " NR " IN (");
    for (uint32_t i = from; i < own->count; i++) { if (i > from) buf_say(&sql, ","); number_in(&sql, own->faults[i].nr); }
    buf_say(&sql, ")");
    return say(s, &sql, r);
}

// Looks at all rows that are held, and puts the good ones where they belong.
static bool look(Session *s, Load *l, Result *r) {
    Own *own = l->own;
    forget_faults(own);
    own->first = own->next;
    own->next += l->held;
    if (!bring(s, l, r)) return false;
    Buf sql = { 0 };
    bool any = false;
    for (uint32_t i = 0; i < l->count; i++) {
        if (plain(&l->targets[i])) continue;
        buf_say(&sql, any ? " WHEN " : "SELECT " NR ", k, left(CASE k ");
        if (!any) for (uint32_t j = i; j < l->count; j++) {
            if (plain(&l->targets[j])) continue;
            buf_say(&sql, "WHEN ");
            number_in(&sql, j);
            buf_say(&sql, " THEN c");
            number_in(&sql, j + 1ull);
            buf_say(&sql, " ");
        }
        if (!any) buf_say(&sql, "END, 200) FROM (SELECT *, CASE WHEN ");
        any = true;
        not_a_value(&sql, &l->targets[i], i);
        buf_say(&sql, " THEN ");
        number_in(&sql, i);
    }
    if (any) {
        buf_say(&sql, " END AS k FROM " TEXTS ") WHERE k IS NOT NULL");
        if (!ask(l, &sql, r, misfit_is) || !without_faults(s, l, 0, false, r)) return false;
    }
    if (own->waits || own->rule_count) {
        buf_say(&sql, own->waits ? "INSERT INTO " ROWS " " : "CREATE OR REPLACE TEMP TABLE bloodql_rows AS ");
        values_out(l, &sql, true);
        if (!say(s, &sql, r)) return false;
    }
    for (uint32_t i = 0; i < own->rule_count; i++) {
        const Rule *rule = &own->rules[i];
        own->why = rule->why;
        for (int again = 0; again < (rule->twice ? 2 : 1); again++) {
            uint32_t before = own->count;
            if (again) {
                // Of rows with the same key the first one is good.
                buf_say(&sql, "SELECT " NR " FROM (SELECT " NR ", row_number() OVER (PARTITION BY ");
                buf_say(&sql, rule->twice);
                buf_say(&sql, " ORDER BY " NR ") AS nth FROM " ROWS " WHERE ");
                bool quoted = false;
                for (const char *p = rule->twice; *p; p++) {
                    if (*p == '"') quoted = !quoted;
                    if (*p == ',' && !quoted) buf_say(&sql, " IS NOT NULL AND"); else buf_add(&sql, p, 1);
                }
                buf_say(&sql, " IS NOT NULL) WHERE nth > 1");
            } else {
                buf_say(&sql, "SELECT " NR " FROM " ROWS " n WHERE " NR " >= ");
                number_in(&sql, own->first);
                buf_say(&sql, " AND ");
                buf_say(&sql, rule->finds);
            }
            if (!ask(l, &sql, r, breaks_is)) return false;
            if (own->count > before && rule->twice) l->clash = true;
            if (!without_faults(s, l, before, true, r)) return false;
        }
    }
    if (own->count) qsort(own->faults, own->count, sizeof *own->faults, by_number);
    if (own->waits) return true;
    load_names(l, &sql, "INSERT INTO ");
    buf_say(&sql, " ");
    if (own->rule_count) { buf_say(&sql, "SELECT "); load_each(l, &sql, EVERY, ", ", "@"); buf_say(&sql, " FROM " ROWS); }
    else values_out(l, &sql, false);
    return say(s, &sql, r);
}

// ---- the loader

static bool duck_load_begin(Session *s, Load *l, Result *r) {
    if (s->open) { result_fail(r, BQL_ERROR, "A transaction is open here. Commit it or roll it back first."); return false; }
    Own *own = calloc(1, sizeof *own);
    if (!own) abort();
    l->own = own;
    own->batch = UINT64_MAX;
    own->waits = l->there != THERE_STOP;
    if (own->waits) l->waiting = copy_text(ROWS);
    if (!duck_begin(s->conn, DUCK_WRITES, r)) return false;
    if (!tell(s, "BEGIN TRANSACTION", r)) { duck_done(s->conn); return false; }
    Buf rows = { 0 };
    if (own->waits) {
        buf_say(&rows, "CREATE TEMP TABLE bloodql_rows AS SELECT ");
        load_each(l, &rows, EVERY, ", ", "@");
        buf_say(&rows, ", 0::bigint AS " NR " FROM ");
        buf_say(&rows, l->table);
        buf_say(&rows, " WHERE false");
    }
    if ((*l->before && !tell(s, l->before, r)) || (own->waits && !say(s, &rows, r)) || (l->there != THERE_COUNT && !read_rules(l, r))) {
        free(rows.data);
        Result *undo = result_new();
        tell(s, "ROLLBACK", undo);
        result_drop(undo);
        duck_done(s->conn);
        return false;
    }
    // Rows that change what is there already meet the keys only at the end.
    if (own->waits) for (uint32_t i = 0; i < own->rule_count; i++) if (own->rules[i].twice) {
        free(own->rules[i].finds); free(own->rules[i].twice); free(own->rules[i].why);
        own->rules[i--] = own->rules[--own->rule_count];
    }
    return true;
}

static bool duck_load_send(Session *s, Load *l, Result *r) {
    Own *own = l->own;
    if (own->batch != l->batch) {
        own->batch = l->batch;
        // Whatever goes wrong here is about all of them, since each row that does not fit was found by asking.
        if (!look(s, l, r)) { l->fatal = true; return false; }
    }
    uint64_t from = own->first + l->from;
    while (own->at < own->count && own->faults[own->at].nr < from) own->at++;
    if (own->at == own->count || own->faults[own->at].nr >= from + l->many) return true;
    const Fault *f = &own->faults[own->at];
    // The good ones before it are in, and this row comes next.
    if (f->nr > from) { l->many = (uint32_t)(f->nr - from); return true; }
    l->fault = 0;
    l->fault_value = f->value;
    if (f->why) result_fail(r, BQL_ERROR, f->why);
    else {
        const Target *t = &l->targets[f->column];
        char why[200], hint[300];
        snprintf(why, sizeof why, "This is no value for %.120s.", t->type);
        result_fail(r, BQL_ERROR, why);
        snprintf(hint, sizeof hint, "column %.250s", t->plain);
        free(r->hint);
        r->hint = copy_text(hint);
    }
    return false;
}

// Of rows with the same key the last one counts, and one without a key is like no other.
static void last_ones(const Load *l, Buf *out) {
    buf_say(out, "(SELECT * FROM " ROWS " WHERE ");
    load_each(l, out, KEYS, " OR ", "@ IS NULL");
    buf_say(out, " UNION ALL SELECT * FROM " ROWS " WHERE ");
    load_each(l, out, KEYS, " AND ", "@ IS NOT NULL");
    buf_say(out, " QUALIFY row_number() OVER (PARTITION BY ");
    load_each(l, out, KEYS, ", ", "@");
    buf_say(out, " ORDER BY " NR " DESC) = 1) n");
}

static void known(const Load *l, Buf *out) {
    buf_say(out, "EXISTS (SELECT 1 FROM ");
    buf_say(out, l->table);
    buf_say(out, " b WHERE ");
    load_each(l, out, KEYS, " AND ", "b.@ = n.@");
    buf_say(out, ")");
}

static bool move_over(Session *s, Load *l, Result *r) {
    Buf sql = { 0 }, others = { 0 };
    if (l->there == THERE_PUT && load_each(l, &others, OTHERS, ", ", "@ = n.@")) {
        buf_say(&sql, "UPDATE ");
        buf_say(&sql, l->table);
        buf_say(&sql, " b SET ");
        buf_add(&sql, others.data, others.len);
        buf_say(&sql, " FROM ");
        last_ones(l, &sql);
        buf_say(&sql, " WHERE ");
        load_each(l, &sql, KEYS, " AND ", "b.@ = n.@");
        if (!say(s, &sql, r)) { free(others.data); return false; }
    }
    free(others.data);
    load_names(l, &sql, "INSERT INTO ");
    buf_say(&sql, " SELECT ");
    load_each(l, &sql, EVERY, ", ", "@");
    buf_say(&sql, " FROM ");
    last_ones(l, &sql);
    buf_say(&sql, " WHERE NOT ");
    known(l, &sql);
    buf_say(&sql, " ORDER BY " NR);
    Duck *d = s->conn;
    DuckResult said;
    bool ok = !duckdb_query(d->con, whole(&sql), &said);
    if (ok) l->fresh = duckdb_rows_changed(&said); else duck_failure(r, duckdb_result_error(&said), NULL);
    duckdb_destroy_result(&said);
    free(sql.data);
    return ok;
}

static bool duck_load_end(Session *s, Load *l, Result *r, bool keep) {
    Own *own = l->own;
    if (keep && own->waits && !move_over(s, l, r)) keep = false;
    if (keep) keep = tell(s, "DROP TABLE IF EXISTS " TEXTS, r) && tell(s, "DROP TABLE IF EXISTS " ROWS, r) && tell(s, "COMMIT", r);
    if (!keep) { Result *undo = result_new(); tell(s, "ROLLBACK", undo); result_drop(undo); }
    duck_done(s->conn);
    return keep;
}

static void duck_load_over(Load *l) {
    Own *own = l->own;
    if (!own) return;
    if (own->piece) duckdb_destroy_data_chunk(&own->piece);
    forget_faults(own);
    free(own->faults);
    for (uint32_t i = 0; i < own->rule_count; i++) { free(own->rules[i].finds); free(own->rules[i].twice); free(own->rules[i].why); }
    free(own->rules);
    free(own);
    free(l->waiting);
    l->own = NULL;
    l->waiting = NULL;
}

// Lists and the like go over as they are, and DuckDB says itself whether it can read them.
static const char *duck_fit(Load *l, uint32_t at, const Target *t, const Cell *c, bool *mine, char *why, size_t room) {
    *mine = false;
    if (!c || c->null || !c->len) return NULL;
    if (t->kind != KIND_BYTES && t->kind != KIND_TEXT && !good_letters((const uint8_t *)c->data, c->len)) return "These bytes are not text in UTF-8.";
    if (begins(t->type, "variant") || begins(t->type, "aggregate_state")) { snprintf(why, room, "DuckDB takes no %.40s from a file.", t->type); return why; }
    if (!nested(t)) return NULL;
    if (c->len == 4 && !memcmp(c->data, "null", 4)) return NULL;
    *mine = true;
    load_put(l, at, LOAD_TEXT, c->data, c->len);
    return NULL;
}

// ---- a file of statements, whose session is closed behind it

static bool duck_script_open(Session *s, Result *r) { return duck_begin(s->conn, DUCK_WRITES, r); }

const Loader duck_loader = { .bytes = 32 << 20, .rows = 120000, .begin = duck_load_begin, .send = duck_load_send, .end = duck_load_end, .statement = duck_one,
    .over = duck_load_over, .fit = duck_fit, .open = duck_script_open };
