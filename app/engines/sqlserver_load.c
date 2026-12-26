// SQL Server accepts at most 1,000 rows in an INSERT with VALUES.
// A whole import, including a new table, belongs to one transaction.
#include "load.h"

#include <stdlib.h>
#include <string.h>

static bool run(Session *s, const char *sql, Result *r) {
    Statement one = { .sql = sql, .expected = -1 };
    Request q = { .statements = 1, .list = &one };
    return sqlserver_statement(s, &q, &one, r) && r->status == BQL_OK;
}

// Keep the error of the row, unless losing the connection makes the outcome uncertain.
static bool undo(Session *s, Result *r) {
    Result *back = result_new();
    bool ok = !s->open || run(s, "ROLLBACK TRANSACTION", back);
    if (!ok) result_fail(r, back->status, back->error ? back->error : "The import could not be rolled back. Reconnect and check the table.");
    result_drop(back);
    return ok;
}

static bool begin(Session *s, Load *l, Result *r) {
    if (s->open) {
        result_fail(r, BQL_ERROR, "Commit or roll back before importing.");
        return false;
    }
    if (!run(s, "BEGIN TRANSACTION", r)) return false;
    if (*l->before && !run(s, l->before, r)) { undo(s, r); return false; }
    Buf *out = &l->other;
    if (l->there == THERE_COUNT) {
        // The join keeps SELECT INTO from giving the waiting table an identity column.
        buf_say(out, "SELECT TOP (0) ");
        load_each(l, out, EVERY, ", ", "a.@");
        buf_say(out, " INTO ");
        load_waiting(l, out);
        buf_say(out, " FROM ");
        buf_say(out, l->table);
        buf_say(out, " a CROSS JOIN (VALUES (1)) b(n)");
        buf_add(out, "", 1);
        if (!run(s, out->data, r)) { undo(s, r); return false; }
        out->len = 0;
        buf_say(out, "INSERT INTO ");
        load_waiting(l, out);
        buf_say(out, " VALUES ");
    } else if (l->there == THERE_STOP) {
        load_names(l, out, "INSERT INTO ");
        buf_say(out, " VALUES ");
    } else {
        buf_say(out, "MERGE INTO ");
        buf_say(out, l->table);
        buf_say(out, " WITH (HOLDLOCK) AS a USING (VALUES ");
    }
    return true;
}

static void match_rows(Load *l, Buf *out) {
    buf_say(out, ") AS b (");
    load_each(l, out, EVERY, ", ", "@");
    buf_say(out, ") ON ");
    load_each(l, out, KEYS, " AND ", "a.@ = b.@");
    if (l->there == THERE_PUT) {
        size_t before = out->len;
        buf_say(out, " WHEN MATCHED THEN UPDATE SET ");
        if (!load_each(l, out, OTHERS, ", ", "a.@ = b.@")) out->len = before;
    }
    buf_say(out, " WHEN NOT MATCHED THEN INSERT (");
    load_each(l, out, EVERY, ", ", "@");
    buf_say(out, ") VALUES (");
    load_each(l, out, EVERY, ", ", "b.@");
    buf_say(out, ") OUTPUT $action;");
}

static bool send_rows(Session *s, Load *l, Result *r) {
    bool match = l->there == THERE_PUT || l->there == THERE_STAY;
    size_t from = l->starts[l->from], end = l->starts[l->from + l->many];
    Buf *out = &l->space;
    out->len = 0;
    buf_add(out, l->other.data, l->other.len);
    // Leave off the comma after the last row.
    buf_add(out, l->rows.data + from, end - from - 1);
    if (match) match_rows(l, out);
    buf_add(out, "", 1);
    Result *said = result_new();
    bool ok = run(s, out->data, said);
    if (!ok) {
        result_fail(r, said->status, said->error ? said->error : "SQL Server refused these rows.");
        // A deadlock or a trigger may already have ended the transaction. Never retry outside it.
        Result *state = result_new();
        uint64_t usable = 0;
        l->fatal = said->status != BQL_ERROR || !run(s, "SELECT XACT_STATE()", state) ||
            !result_number(state, &usable) || usable != 1;
        result_drop(state);
    } else if (match) {
        for (uint64_t i = 0; i < said->rows; i++) {
            size_t n;
            const char *action = result_cell(said, i, 0, &n);
            if (action && n == 6 && !memcmp(action, "INSERT", 6)) l->fresh++;
        }
    }
    result_drop(said);
    return ok;
}

static bool finish(Session *s, Load *l, Result *r, bool keep) {
    (void)l;
    if (!keep) return undo(s, r);
    if (run(s, "COMMIT TRANSACTION", r)) return true;
    undo(s, r);
    return false;
}

const Loader sqlserver_loader = { .bytes = 2 << 20, .rows = 1000, .begin = begin, .send = send_rows, .end = finish,
                                  .statement = sqlserver_statement };
