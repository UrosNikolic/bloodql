// Rows from a file into Cloudflare D1. All the rows of a journey go as one JSON text that SQLite takes apart, so thousands
// of them need one statement and one value, and whole numbers of any size arrive as they are.
#include "d1.h"
#include "load.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool together(Session *s, const char *all, uint32_t count, bool force, Result *r) {
    D1Batch b = { 0 };
    bool ok = true;
    for (uint32_t i = 0; ok && i < count; i++, all += strlen(all) + 1) ok = d1_add_sql(&b, all, r);
    ok = ok && d1_send(s, &b, NULL, 0, force, r);
    d1_drop(&b);
    return ok;
}

static bool d1_together(Session *s, const char *all, uint32_t count, uint32_t *done, Result *r) {
    bool ok = together(s, all, count, false, r);
    *done = ok ? count : 0;
    return ok;
}

static bool d1_one(Session *s, Request *q, const Statement *st, Result *r) {
    (void)q;
    return together(s, st->sql, 1, false, r);
}

static bool d1_far(const Session *s) { (void)s; return true; }

static bool d1_load_begin(Session *s, Load *l, Result *r) {
    if (!*l->before) return true;
    // A table that is made while the person stops is there all the same, and then it has to go again.
    d1_hold(s, true);
    bool made = together(s, l->before, 1, false, r);
    d1_hold(s, false);
    if (!made) return false;
    l->made = true;
    return true;
}

// The rows as a list of lists. Bytes go as `{"x":"00ff"}`, and `bytes` tells which columns have any.
static void rows_as_json(const Load *l, Buf *out, bool *bytes) {
    buf_say(out, "[");
    for (uint32_t row = 0; row < l->many; row++) {
        const char *p = l->rows.data + l->starts[l->from + row];
        buf_say(out, row ? ",[" : "[");
        for (uint32_t i = 0; i < l->count; i++) {
            int as = *p++;
            uint64_t n;
            memcpy(&n, p, 8);
            p += 8;
            if (i) buf_say(out, ",");
            if (as == 0) buf_say(out, "null");
            else if (as == 1) json_text(out, p, n);
            else if (as == 3) d1_number(out, p, n);
            else {
                bytes[i] = true;
                buf_say(out, "{\"x\":\"");
                for (uint64_t k = 0; k < n; k++) { char pair[2]; hex_of(pair, p + k, 1); buf_add(out, pair, 2); }
                buf_say(out, "\"}");
            }
            p += n;
        }
        buf_say(out, "]");
    }
    buf_say(out, "]");
    buf_add(out, "", 1);
}

// The values of a row, named c1, c2 and so on, and `at`, which is its place in the list.
static void rows_as_table(const Load *l, Buf *out, const bool *bytes) {
    char one[160];
    buf_say(out, "SELECT ");
    for (uint32_t i = 0; i < l->count; i++) {
        int n = bytes[i]
            ? snprintf(one, sizeof one, "CASE json_type(value, '$[%u]') WHEN 'object' THEN unhex(value ->> '$[%u].x') ELSE value ->> %u END AS c%u, ", i, i, i, i + 1)
            : snprintf(one, sizeof one, "value ->> %u AS c%u, ", i, i + 1);
        buf_add(out, one, (size_t)n);
    }
    buf_say(out, "key AS at FROM json_each(?1)");
}

// Rows that are there take the values of the file, and the others are put in. They are two statements, since a file may
// leave out what a new row would need. Of rows with the same key the last one counts, and a missing key is like no other.
static bool add_changing(const Load *l, D1Batch *b, const Statement *st, const char *rows, Result *r) {
    Buf last = { 0 }, sql = { 0 };
    buf_say(&last, "(SELECT *, max(at) FROM (");
    buf_say(&last, rows);
    buf_say(&last, ") GROUP BY ");
    load_each(l, &last, KEYS, ", ", "c#");
    buf_say(&last, ", CASE WHEN ");
    load_each(l, &last, KEYS, " OR ", "c# IS NULL");
    buf_say(&last, " THEN at END) bloodql_new");
    buf_add(&last, "", 1);
    Statement one = *st;
    buf_say(&sql, "UPDATE ");
    buf_say(&sql, l->table);
    buf_say(&sql, " AS bloodql_old SET ");
    load_each(l, &sql, OTHERS, ", ", "@ = bloodql_new.c#");
    buf_say(&sql, " FROM ");
    buf_say(&sql, last.data);
    buf_say(&sql, " WHERE ");
    load_each(l, &sql, KEYS, " AND ", "bloodql_old.@ = bloodql_new.c#");
    buf_add(&sql, "", 1);
    one.sql = sql.data;
    bool ok = d1_add(b, &one, 0, false, r);
    sql.len = 0;
    load_names(l, &sql, "INSERT INTO ");
    buf_say(&sql, " SELECT ");
    load_each(l, &sql, EVERY, ", ", "c#");
    buf_say(&sql, " FROM ");
    buf_say(&sql, last.data);
    buf_say(&sql, " WHERE NOT EXISTS (SELECT 1 FROM ");
    buf_say(&sql, l->table);
    buf_say(&sql, " AS bloodql_old WHERE ");
    load_each(l, &sql, KEYS, " AND ", "bloodql_old.@ = bloodql_new.c#");
    buf_say(&sql, ") ORDER BY at");
    buf_add(&sql, "", 1);
    one.sql = sql.data;
    ok = ok && d1_add(b, &one, 0, false, r);
    free(last.data);
    free(sql.data);
    return ok;
}

static bool add_putting(const Load *l, D1Batch *b, const Statement *st, const char *rows, Result *r) {
    Buf sql = { 0 };
    load_names(l, &sql, "INSERT INTO ");
    buf_say(&sql, " SELECT ");
    load_each(l, &sql, EVERY, ", ", "c#");
    buf_say(&sql, " FROM (");
    buf_say(&sql, rows);
    // Without a WHERE the ON of a conflict would be read as the ON of a join.
    buf_say(&sql, ") WHERE true");
    if (l->there != THERE_STOP) {
        buf_say(&sql, " ON CONFLICT (");
        load_each(l, &sql, KEYS, ", ", "@");
        buf_say(&sql, ") DO NOTHING");
    }
    buf_add(&sql, "", 1);
    Statement one = *st;
    one.sql = sql.data;
    bool ok = d1_add(b, &one, 0, false, r);
    free(sql.data);
    return ok;
}

// How many rows there are, how many different keys, and how many of those the table has. A key that comes again in a later
// journey counts once more, since nothing can wait in Cloudflare until all of them are there.
static bool count(Session *s, Load *l, const Statement *st, const char *rows, Result *r) {
    Buf sql = { 0 };
    buf_say(&sql, "WITH bloodql_new AS MATERIALIZED (");
    buf_say(&sql, rows);
    buf_say(&sql, ") SELECT (SELECT count(*) FROM bloodql_new), (SELECT count(*) FROM (SELECT DISTINCT ");
    load_each(l, &sql, KEYS, ", ", "c#");
    buf_say(&sql, ", CASE WHEN ");
    load_each(l, &sql, KEYS, " OR ", "c# IS NULL");
    buf_say(&sql, " THEN at END FROM bloodql_new)), (SELECT count(*) FROM (SELECT DISTINCT ");
    load_each(l, &sql, KEYS, ", ", "c#");
    buf_say(&sql, " FROM bloodql_new) a JOIN ");
    buf_say(&sql, l->table);
    buf_say(&sql, " b ON ");
    load_each(l, &sql, KEYS, " AND ", "b.@ = a.c#");
    buf_say(&sql, ")");
    buf_add(&sql, "", 1);
    Statement one = *st;
    one.sql = sql.data;
    Result *said = result_new();
    bool ok = (d1_ask(s, &one, said) && said->rows == 1) || d1_fail(r, said->status == BQL_OK ? BQL_ERROR : said->status, said->code, said->error ? said->error : "The rows could not be counted.");
    uint64_t *const to[] = { &l->count_of.rows, &l->count_of.keys, &l->count_of.there };
    for (uint32_t i = 0; ok && i < 3; i++) {
        size_t len;
        const char *text = result_cell(said, 0, i, &len);
        uint64_t n = 0;
        for (size_t k = 0; text && k < len; k++) n = n * 10 + (uint64_t)(text[k] - '0');
        *to[i] += n;
    }
    result_drop(said);
    free(sql.data);
    return ok;
}

// Whether what the database said is about a row, so that the others may still fit.
static bool about_a_row(const char *why) { return why && (strcasestr(why, "constraint") || strcasestr(why, "cannot store ") || strcasestr(why, "datatype mismatch")); }

static bool d1_load_send(Session *s, Load *l, Result *r) {
    uint32_t others = 0;
    for (uint32_t i = 0; i < l->count; i++) others += !l->targets[i].key;
    bool changing = l->there == THERE_PUT && others;
    bool *bytes = calloc(l->count, sizeof *bytes);
    if (!bytes) abort();
    Buf json = { 0 }, rows = { 0 };
    rows_as_json(l, &json, bytes);
    rows_as_table(l, &rows, bytes);
    buf_add(&rows, "", 1);
    const char *value = json.data;
    Statement st = { .params = 1, .values = &value, .expected = -1 };
    if (l->there == THERE_COUNT) {
        bool counted = count(s, l, &st, rows.data, r);
        l->fatal = !counted;
        free(json.data); free(rows.data); free(bytes);
        return counted;
    }
    D1Batch b = { 0 };
    bool ok = (changing ? add_changing : add_putting)(l, &b, &st, rows.data, r);
    // Only the rows that are new count, which are those of the last statement.
    d1_hold(s, true);
    ok = ok && d1_send(s, &b, NULL, 0, false, r);
    d1_hold(s, false);
    if (ok) l->fresh += r->affected; else l->fatal = !about_a_row(r->error);
    d1_drop(&b);
    free(json.data); free(rows.data); free(bytes);
    return ok;
}

static bool d1_load_end(Session *s, Load *l, Result *r, bool keep) {
    if (keep || !l->made || !*l->undo) return keep;
    Result *undo = result_new();
    if (together(s, l->undo, 1, true, undo)) l->in = 0;
    else d1_fail(r, BQL_ERROR, "undo", "Cloudflare D1 could not remove the new table. Check it before trying again.");
    result_drop(undo);
    return keep;
}

const Loader d1_loader = { .bytes = 1 << 20, .rows = 20000, .counts = true, .begin = d1_load_begin, .send = d1_load_send, .end = d1_load_end,
    .statement = d1_one, .far = d1_far, .together = d1_together };
