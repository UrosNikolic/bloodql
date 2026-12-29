// Rows from a file into Trino. A statement holds up to a million letters, and the server reads a list for every column many
// times faster than a list of rows. Nothing can be taken back here, so rows of a larger file wait in a table beside the real one
// and all go over in one statement.
#include "load.h"
#include "trino.h"

#include <openssl/rand.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// `query.max-length` of the server counts letters, and is a million unless somebody changed it.
enum { MOST = 1000000, LARGEST = 700000, SMALLEST = 20000 };

typedef struct {
    size_t most;
    uint64_t at;
    bool waits;
} Own;

// The values of one column, inside a text of SQL.
static void in_quotes(Buf *out, const char *p, size_t n) {
    for (const char *q; n && (q = memchr(p, '\'', n)); n -= (size_t)(q + 1 - p), p = q + 1) { buf_add(out, p, (size_t)(q + 1 - p)); buf_say(out, "'"); }
    buf_add(out, p, n);
}

static bool begins(const char *type, const char *with) { return strncasecmp(type, with, strlen(with)) == 0; }

static bool nested(const char *type) { return begins(type, "array(") || begins(type, "map(") || begins(type, "row("); }

// What makes a value of the column's type out of the text of it.
static void as_type(Buf *out, const Target *t, uint32_t i) {
    char c[32];
    snprintf(c, sizeof c, "c%u", i + 1);
    if (!strcasecmp(t->type, "varchar")) { buf_say(out, c); return; }
    if (!strcasecmp(t->type, "json")) { buf_say(out, "json_parse("); buf_say(out, c); buf_say(out, ")"); return; }
    if (t->kind == KIND_BYTES) { buf_say(out, "from_hex("); buf_say(out, c); buf_say(out, ")"); return; }
    if (nested(t->type)) { snprintf(c, sizeof c, "json_parse(c%u)", i + 1); trino_from_json(out, c, t->type); return; }
    buf_say(out, "CAST(");
    buf_say(out, c);
    buf_say(out, " AS ");
    buf_say(out, t->type);
    buf_say(out, ")");
}

// The next rows as an INSERT, as many as one statement holds. `at` gets a column of its own when it matters which row came last.
static uint32_t write_rows(const Load *l, const char *into, bool at, Buf *sql) {
    const Own *own = l->own;
    Buf *lists = calloc(l->count, sizeof *lists), one = { 0 };
    size_t *before = calloc(l->count, sizeof *before);
    if (!lists || !before) abort();
    buf_say(sql, "INSERT INTO ");
    buf_say(sql, into);
    buf_say(sql, " (");
    load_each(l, sql, EVERY, ", ", "@");
    buf_say(sql, at ? ", bloodql_at) SELECT " : ") SELECT ");
    for (uint32_t i = 0; i < l->count; i++) { if (i) buf_say(sql, ", "); as_type(sql, &l->targets[i], i); }
    char text[64];
    if (at) { snprintf(text, sizeof text, ", at + %llu", (unsigned long long)own->at); buf_say(sql, text); }
    buf_say(sql, " FROM UNNEST(");
    // The rest is the same for any rows.
    size_t size = sql->len + 60 * (size_t)l->count + 80;
    uint32_t row = 0;
    for (; row < l->many; row++) {
        const char *p = l->rows.data + l->starts[l->from + row];
        size_t more = size;
        for (uint32_t i = 0; i < l->count; i++) {
            int as = *p++;
            uint64_t n;
            memcpy(&n, p, 8);
            p += 8;
            before[i] = lists[i].len;
            if (row) buf_say(&lists[i], ",");
            if (as == LOAD_NULL) buf_say(&lists[i], "null");
            else {
                one.len = 0;
                if (as == LOAD_BYTES) {
                    static const char hex[] = "0123456789abcdef";
                    buf_room(&one, n * 2 + 3);
                    one.data[one.len++] = '"';
                    for (uint64_t k = 0; k < n; k++) { one.data[one.len++] = hex[(uint8_t)p[k] >> 4]; one.data[one.len++] = hex[p[k] & 15]; }
                    one.data[one.len++] = '"';
                } else json_text(&one, p, n);
                in_quotes(&lists[i], one.data, one.len);
            }
            p += n;
            more += lists[i].len - before[i];
        }
        if (row && more > own->most) { for (uint32_t i = 0; i < l->count; i++) lists[i].len = before[i]; break; }
        size = more;
    }
    for (uint32_t i = 0; i < l->count; i++) {
        buf_say(sql, i ? ", CAST(json_parse('[" : "CAST(json_parse('[");
        buf_add(sql, lists[i].data, lists[i].len);
        buf_say(sql, "]') AS array(varchar))");
        free(lists[i].data);
    }
    buf_say(sql, at ? ") WITH ORDINALITY AS bloodql_new (" : ") AS bloodql_new (");
    load_each(l, sql, EVERY, ", ", "c#");
    buf_say(sql, at ? ", at)" : ")");
    buf_add(sql, "", 1);
    free(lists);
    free(before);
    free(one.data);
    return row;
}

// ---- the table where rows wait

static bool make_waiting(Session *s, Load *l, Result *r) {
    Own *own = l->own;
    Buf name = { 0 }, sql = { 0 };
    // In the schema of the table, where the person may write.
    const char *dot = NULL;
    bool quoted = false;
    for (const char *p = l->table; *p; p++) if (*p == '"') quoted = !quoted; else if (*p == '.' && !quoted) dot = p;
    if (dot) buf_add(&name, l->table, (size_t)(dot + 1 - l->table));
    unsigned char some[6];
    char mine[40];
    if (RAND_bytes(some, sizeof some) != 1) abort();
    snprintf(mine, sizeof mine, "bloodql_rows_%02x%02x%02x%02x%02x%02x", some[0], some[1], some[2], some[3], some[4], some[5]);
    buf_say(&name, mine);
    buf_add(&name, "", 1);
    buf_say(&sql, "CREATE TABLE ");
    buf_say(&sql, name.data);
    buf_say(&sql, " AS SELECT ");
    load_each(l, &sql, EVERY, ", ", "@");
    if (l->there != THERE_STOP) buf_say(&sql, ", bigint '0' AS bloodql_at");
    buf_say(&sql, " FROM ");
    buf_say(&sql, l->table);
    buf_say(&sql, " WITH NO DATA");
    buf_add(&sql, "", 1);
    own->waits = trino_say(s, sql.data, false, r);
    free(sql.data);
    if (own->waits) l->waiting = name.data; else free(name.data);
    return own->waits;
}

// Of rows with the same key the last one counts, and one without a key is like no other.
static void last_ones(const Load *l, Buf *out) {
    buf_say(out, "(SELECT ");
    load_each(l, out, EVERY, ", ", "@");
    buf_say(out, " FROM (SELECT *, row_number() OVER (PARTITION BY ");
    load_each(l, out, KEYS, ", ", "@");
    buf_say(out, " ORDER BY bloodql_at DESC) AS bloodql_nth FROM ");
    buf_say(out, l->waiting);
    buf_say(out, ") WHERE bloodql_nth = 1 OR ");
    load_each(l, out, KEYS, " OR ", "@ IS NULL");
    buf_say(out, ") AS bloodql_new");
}

static bool move_over(Session *s, Load *l, Result *r) {
    Buf sql = { 0 };
    if (l->there == THERE_STOP) {
        load_names(l, &sql, "INSERT INTO ");
        buf_say(&sql, " SELECT ");
        load_each(l, &sql, EVERY, ", ", "@");
        buf_say(&sql, " FROM ");
        buf_say(&sql, l->waiting);
    } else {
        // How many are new is only known before.
        Result *said = result_new();
        buf_say(&sql, "SELECT count(*) FROM ");
        last_ones(l, &sql);
        buf_say(&sql, " WHERE NOT EXISTS (SELECT 1 FROM ");
        buf_say(&sql, l->table);
        buf_say(&sql, " AS bloodql_old WHERE ");
        load_each(l, &sql, KEYS, " AND ", "bloodql_old.@ = bloodql_new.@");
        buf_say(&sql, ")");
        buf_add(&sql, "", 1);
        bool ok = trino_say(s, sql.data, false, said) && result_number(said, &l->fresh);
        if (!ok) { result_fail(r, said->status == BQL_OK ? BQL_ERROR : said->status, said->error ? said->error : "The rows could not be counted."); r->code = copy_text(said->code); }
        result_drop(said);
        if (!ok) { free(sql.data); return false; }
        sql.len = 0;
        buf_say(&sql, "MERGE INTO ");
        buf_say(&sql, l->table);
        buf_say(&sql, " AS bloodql_old USING ");
        last_ones(l, &sql);
        buf_say(&sql, " ON ");
        load_each(l, &sql, KEYS, " AND ", "bloodql_old.@ = bloodql_new.@");
        uint32_t others = 0;
        for (uint32_t i = 0; i < l->count; i++) others += !l->targets[i].key;
        if (l->there == THERE_PUT && others) {
            buf_say(&sql, " WHEN MATCHED THEN UPDATE SET ");
            load_each(l, &sql, OTHERS, ", ", "@ = bloodql_new.@");
        }
        buf_say(&sql, " WHEN NOT MATCHED THEN INSERT (");
        load_each(l, &sql, EVERY, ", ", "@");
        buf_say(&sql, ") VALUES (");
        load_each(l, &sql, EVERY, ", ", "bloodql_new.@");
        buf_say(&sql, ")");
    }
    buf_add(&sql, "", 1);
    bool ok = trino_say(s, sql.data, false, r);
    free(sql.data);
    return ok;
}

// ---- the loader

static bool trino_know(Session *s, Load *l, Result *r) {
    (void)s;
    (void)r;
    Own *own = calloc(1, sizeof *own);
    if (!own) abort();
    own->most = MOST;
    l->own = own;
    l->largest = LARGEST;
    return true;
}

static void trino_over(Load *l) {
    free(l->own);
    free(l->waiting);
    l->own = NULL;
    l->waiting = NULL;
}

// Hive and others have no columns that need a value. The table is made all the same, since every row was checked for that.
static char *without_needs(const char *sql) {
    Buf out = { 0 };
    static const char needs[] = " not null";
    for (const char *p = sql, *q;; p = q + sizeof needs - 1) {
        q = strstr(p, needs);
        // Each column has a line of its own, and only the end of one is meant.
        while (q && q[sizeof needs - 1] != ',' && q[sizeof needs - 1] != '\n') q = strstr(q + 1, needs);
        if (!q) { buf_say(&out, p); break; }
        buf_add(&out, p, (size_t)(q - p));
    }
    buf_add(&out, "", 1);
    return out.data;
}

static bool trino_load_begin(Session *s, Load *l, Result *r) {
    if (*l->before) {
        bool ok = trino_say(s, l->before, false, r);
        if (!ok && r->status == BQL_ERROR && r->error && strstr(r->error, "non-null column")) {
            char *sql = without_needs(l->before);
            result_forget(r);
            ok = trino_say(s, sql, false, r);
            free(sql);
        }
        if (!ok) return false;
        l->made = true;
    }
    // Which rows are there already is only asked once all of them wait.
    return l->there == THERE_STOP || make_waiting(s, l, r);
}

// Whether what the server said is about a row, so that the others may still fit.
static bool about_a_row(const char *code) {
    static const char *const names[] = { "INVALID_CAST_ARGUMENT", "NUMERIC_VALUE_OUT_OF_RANGE", "CONSTRAINT_VIOLATION", "INVALID_FUNCTION_ARGUMENT", "JDBC_NON_TRANSIENT_ERROR", "EXCEEDED_FUNCTION_MEMORY_LIMIT" };
    for (size_t i = 0; code && i < sizeof names / sizeof *names; i++) if (!strcmp(code, names[i])) return true;
    return false;
}

static bool trino_load_send(Session *s, Load *l, Result *r) {
    Own *own = l->own;
    for (;;) {
        Buf sql = { 0 };
        uint32_t offered = l->many;
        bool first = !own->waits && !l->direct && !l->in;
        const char *into = own->waits ? l->waiting : l->table;
        uint32_t took = write_rows(l, into, l->there != THERE_STOP, &sql);
        // A small file is one statement anyway.
        if (first && !(l->last && !l->from && took == l->held)) {
            Result *said = result_new();
            bool waits = make_waiting(s, l, said), stopped = said->status == BQL_CANCELLED || said->status == BQL_LOST;
            if (!waits && stopped) { result_fail(r, said->status, said->error); l->fatal = true; }
            result_drop(said);
            free(sql.data);
            if (!waits && stopped) return false;
            // Where no table can be made, they go in one part after the other, and the person hears that.
            l->direct = !waits;
            continue;
        }
        l->many = took;
        bool ok = trino_say(s, sql.data, false, r);
        free(sql.data);
        if (ok) { own->at += took; return true; }
        if (r->code && !strcmp(r->code, "QUERY_TEXT_TOO_LARGE") && own->most > SMALLEST) {
            own->most /= 2;
            result_forget(r);
            l->many = offered;
            continue;
        }
        l->fatal = !about_a_row(r->code);
        return false;
    }
}

static bool trino_load_end(Session *s, Load *l, Result *r, bool keep) {
    Own *own = l->own;
    if (keep && own->waits && !move_over(s, l, r)) keep = false;
    Buf sql = { 0 };
    if (own->waits) {
        buf_say(&sql, "DROP TABLE ");
        buf_say(&sql, l->waiting);
        buf_add(&sql, "", 1);
        Result *said = result_new();
        if (!trino_say(s, sql.data, true, said)) {
            char why[200];
            snprintf(why, sizeof why, "The rows waited in %.120s, and Trino did not delete it. You can delete it now.", l->waiting);
            session_note(s, 'w', why);
        }
        result_drop(said);
        free(sql.data);
    }
    if (keep || !l->made || !*l->undo) return keep;
    Result *undo = result_new();
    if (trino_say(s, l->undo, true, undo)) l->in = 0;
    else {
        result_fail(r, BQL_ERROR, "Trino could not remove the new table. Check it before trying again.");
        free(r->code);
        r->code = copy_text("undo");
    }
    result_drop(undo);
    return keep;
}

static bool trino_statement(Session *s, Request *q, const Statement *st, Result *r) {
    (void)q;
    return trino_say(s, st->sql, false, r);
}

// Lists, maps and rows go over as JSON, which is how another database hands them out as well.
static const char *trino_fit(Load *l, uint32_t at, const Target *t, const Cell *c, bool *mine, char *why, size_t room) {
    *mine = false;
    if (begins(t->type, "interval") || begins(t->type, "HyperLogLog") || begins(t->type, "variant")) {
        if (!c || c->null || !c->len) return NULL;
        *mine = true;
        snprintf(why, room, "Trino takes no %s from a file.", t->type);
        return why;
    }
    if (!nested(t->type) || !c || c->null || !c->len) return NULL;
    *mine = true;
    if (!is_json(c->data, c->len) || (*c->data != '[' && *c->data != '{')) return "This is not a list the way JSON writes one.";
    if (!strcasestr(t->type, "row(")) { load_put(l, at, LOAD_LIST, c->data, c->len); return NULL; }
    Buf out = { 0 }, wrong = { 0 };
    bool ok = trino_placed(&out, t->type, c->data, c->len, &wrong);
    if (ok) load_put(l, at, LOAD_LIST, out.data, out.len);
    else snprintf(why, room, "%.*s", (int)wrong.len, wrong.data);
    free(out.data);
    free(wrong.data);
    return ok ? NULL : why;
}

const Loader trino_loader = { .bytes = 4 << 20, .rows = 100000, .begin = trino_load_begin, .send = trino_load_send, .end = trino_load_end,
    .statement = trino_statement, .know = trino_know, .over = trino_over, .fit = trino_fit, .waits = true };
