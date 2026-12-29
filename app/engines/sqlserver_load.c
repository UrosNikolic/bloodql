// Rows go to SQL Server the way its own tools send them, as INSERT BULK and a stream of rows. Most values travel as text, and the
// server turns them into the type of their column. Rows that may be there already wait in a table of the session first.
// A whole import, including a new table, belongs to one transaction.
#include "load.h"
#include "tds.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { WHOLE, REAL, SHORT, LONG, BYTES, MANY_BYTES, EXACT, TRUTH, MOMENT };
// The number that a waiting row has in the file, so that of two rows with one key the right one counts.
#define NUMBER "[bloodql row]"
// So much is held before the server gets to work on it.
enum { AHEAD = 128 << 10, MOST_KEYS = 8 };

typedef struct {
    // One of the columns counts by itself, and these ones may be empty.
    bool numbered, *empty;
    // The rows go through a table of their own first.
    bool waits;
    // `ordered` also says that the rows come in the order of the table, so the server need not sort them.
    Buf head, bulk, ordered, match;
    // The whole numbers by which the table is ordered. A column knows its place among them, counted from one.
    uint32_t keys;
    uint8_t *place;
    bool down[MOST_KEYS];
    int64_t key[MOST_KEYS], before[MOST_KEYS];
    // The key of every row that is held, when it is one number.
    int64_t *held;
    uint32_t room;
    // Whether every row of this batch came behind the one before, whether one did not after that was announced,
    // whether a message is on its way, how much of the rows went with it, and whether this batch waits until it is whole.
    bool climbs, loose, sending, told, stuck;
    size_t out;
} Own;

static bool run(Session *s, const char *sql, Result *r) {
    Statement one = { .sql = sql, .expected = -1 };
    Request q = { .statements = 1, .list = &one };
    return sqlserver_statement(s, &q, &one, r) && r->status == BQL_OK;
}

static bool is_type(const char *type, const char *name) {
    size_t n = strlen(name);
    return !strncasecmp(type, name, n) && (!type[n] || type[n] == '(' || type[n] == ' ');
}

// These come as text, and only a function of the server makes one that also knows its coordinate system.
static bool is_shape(const Target *t) { return is_type(t->type, "geometry") || is_type(t->type, "geography"); }

int sqlserver_form(const Target *t) {
    bool max = strcasestr(t->type, "(max)") != NULL;
    switch (t->kind) {
        case KIND_WHOLE: return WHOLE;
        case KIND_REAL: return REAL;
        case KIND_BOOL: return TRUTH;
        case KIND_EXACT: return t->digits > 0 && t->digits <= 38 && !is_type(t->type, "money") && !is_type(t->type, "smallmoney") ? EXACT : SHORT;
        // With a zone it goes as text.
        case KIND_DATE: case KIND_STAMP: return is_type(t->type, "time") ? SHORT : MOMENT;
        case KIND_BYTES: return max || is_type(t->type, "image") ? MANY_BYTES : BYTES;
        default: return max || is_type(t->type, "text") || is_type(t->type, "ntext") || is_type(t->type, "xml") || is_type(t->type, "json") ||
            is_shape(t) || t->length > 4000 ? LONG : SHORT;
    }
}

// A number that has the size of its column needs no work there, and only then is an order of any use.
static int whole_size(const Target *t) { return t->bits ? t->bits / 8 : 8; }

static const char *const announced[] = { "bigint", "float", "nvarchar(4000)", "nvarchar(max)", "varbinary(8000)", "varbinary(max)", "decimal", "bit", "datetime2(7)" };

static void describe(Buf *out, const Target *t, bool empty) {
    static const uint8_t collation[5] = { 0x09, 0x04, 0xd0, 0x00, 0x34 };
    tds_put(out, 0, 4); // User type
    // The server wants to hear what it knows already, whether the column may be empty.
    tds_put(out, empty ? 9 : 8, 2);
    switch (t->form) {
        case WHOLE: tds_put(out, 0x26, 1); tds_put(out, (uint64_t)whole_size(t), 1); break;
        case REAL: tds_put(out, 0x086d, 2); break;
        case TRUTH: tds_put(out, 0x0168, 2); break;
        case MOMENT: tds_put(out, 0x072a, 2); break;
        case EXACT:
            tds_put(out, 0x116a, 2);
            tds_put(out, (uint64_t)t->digits, 1);
            tds_put(out, (uint64_t)t->scale, 1);
            break;
        case SHORT: case LONG:
            tds_put(out, 0xe7, 1);
            tds_put(out, t->form == LONG ? 0xffff : 8000, 2);
            tds_add(out, collation, sizeof collation);
            break;
        default:
            tds_put(out, 0xa5, 1);
            tds_put(out, t->form == MANY_BYTES ? 0xffff : 8000, 2);
    }
    // Only its place counts, and a name has at most 128 letters.
    Buf wide = { 0 };
    tds_utf16(&wide, t->plain);
    tds_put(out, wide.len / 2, 1);
    tds_add(out, wide.data, wide.len);
    free(wide.data);
}

// Where the next `n` bytes go.
static uint8_t *room(Buf *out, size_t n) {
    tds_reserve(out, out->len + n);
    out->len += n;
    return (uint8_t *)out->data + out->len - n;
}

// UTF-8 that was looked at before, as UTF-16.
static size_t widen(uint8_t *to, const uint8_t *p, size_t n) {
    uint8_t *start = to;
    for (const uint8_t *end = p + n; p < end; ) {
        uint32_t c = *p++;
        if (c >= 0xf0) { c = (c & 7) << 18 | (p[0] & 0x3fu) << 12 | (p[1] & 0x3fu) << 6 | (p[2] & 0x3fu); p += 3; }
        else if (c >= 0xe0) { c = (c & 15) << 12 | (p[0] & 0x3fu) << 6 | (p[1] & 0x3fu); p += 2; }
        else if (c >= 0x80) { c = (c & 31) << 6 | (p[0] & 0x3fu); p++; }
        if (c > 0xffff) {
            c -= 0x10000;
            uint32_t high = 0xd800 | c >> 10;
            *to++ = (uint8_t)high; *to++ = (uint8_t)(high >> 8);
            c = 0xdc00 | (c & 0x3ff);
        }
        *to++ = (uint8_t)c; *to++ = (uint8_t)(c >> 8);
    }
    return (size_t)(to - start);
}

// A number that was looked at before and has no more digits after its point than the column.
static void exact(Buf *out, const char *p, size_t n, int scale) {
    unsigned __int128 v = 0;
    const char *end = p + n;
    bool minus = p < end && *p == '-', behind = false;
    for (p += minus; p < end; p++) {
        if (*p == '.') { behind = true; continue; }
        v = v * 10 + (unsigned)(*p - '0');
        scale -= behind;
    }
    while (scale-- > 0) v *= 10;
    uint8_t *to = room(out, 18);
    to[0] = 17;
    to[1] = !minus;
    for (int i = 0; i < 16; i++) to[2 + i] = (uint8_t)(v >> (8 * i));
}

// Whether a value has the room that its form gives it, two bytes for its length and 8,000 for itself.
bool sqlserver_fits(const Target *t, const char *p, size_t n) {
    if (t->form == BYTES) return n <= 8000;
    if (t->form != SHORT || n <= 4000) return true;
    size_t units = 0;
    for (size_t i = 0; i < n; i++) units += ((uint8_t)p[i] & 0xC0) != 0x80 ? (uint8_t)p[i] >= 0xF0 ? 2 : 1 : 0;
    return units <= 4000;
}

static unsigned part(const char *p, int n) {
    unsigned v = 0;
    while (n--) v = v * 10 + (unsigned)(*p++ - '0');
    return v;
}

// `2026-01-02` or `2026-01-02T03:04:05.123`, as tenths of microseconds since midnight and days since the year 1.
static void moment(Buf *out, const char *p, size_t n) {
    unsigned y = part(p, 4), m = part(p + 5, 2), d = part(p + 8, 2);
    // The year begins in March here, so that the day that comes and goes is its last one.
    unsigned from = m > 2 ? y : y - 1, month = m > 2 ? m - 3 : m + 9;
    unsigned days = 365 * from + from / 4 - from / 100 + from / 400 + (153 * month + 2) / 5 + d - 307;
    uint64_t t = 0;
    if (n >= 16) t = part(p + 11, 2) * 3600u + part(p + 14, 2) * 60u;
    if (n >= 19) t += part(p + 17, 2);
    t *= 10000000;
    uint64_t one = 1000000;
    for (size_t i = 20; i < n && one; i++, one /= 10) t += (uint64_t)(p[i] - '0') * one;
    // The eighth digit rounds, and midnight at the end of a day or a leap second belongs to the next one.
    if (n > 27 && p[27] >= '5') t++;
    if (t >= 864000000000) { t -= 864000000000; days++; }
    uint8_t *to = room(out, 9);
    to[0] = 8;
    for (int i = 0; i < 5; i++) to[1 + i] = (uint8_t)(t >> (8 * i));
    for (int i = 0; i < 3; i++) to[6 + i] = (uint8_t)(days >> (8 * i));
}

void sqlserver_put(Load *l, uint32_t at, bool null, const char *p, size_t n) {
    Buf *out = &l->rows;
    Own *own = l->own;
    int form = l->targets[at].form;
    if (!at) {
        tds_put(out, 0xd1, 1);
        // While values are only tried nothing is set up yet, and nothing is sent.
        if (own && own->waits) { tds_put(out, 8, 1); tds_put(out, l->held, 8); }
    }
    if (null) {
        if (form == SHORT || form == BYTES) tds_put(out, 0xffff, 2);
        else if (form == LONG || form == MANY_BYTES) tds_put(out, UINT64_MAX, 8);
        else tds_put(out, 0, 1);
        return;
    }
    if (form == WHOLE) {
        bool minus = n && *p == '-';
        uint64_t v = 0;
        for (size_t i = minus; i < n; i++) v = v * 10 + (uint64_t)(p[i] - '0');
        if (minus) v = 0 - v;
        int size = whole_size(&l->targets[at]);
        tds_put(out, (uint64_t)size, 1);
        tds_put(out, v, (unsigned)size);
        if (own && own->place[at]) {
            own->key[own->place[at] - 1] = (int64_t)v;
            if (own->keys == 1) {
                if (l->held >= own->room) {
                    own->room = own->room ? own->room * 2 : 4096;
                    own->held = realloc(own->held, own->room * sizeof *own->held);
                    if (!own->held) abort();
                }
                own->held[l->held] = (int64_t)v;
            }
        }
    } else if (form == REAL) {
        char text[128];
        size_t k = n < sizeof text - 1 ? n : sizeof text - 1;
        memcpy(text, p, k);
        text[k] = 0;
        double v = strtod(text, NULL);
        uint64_t bits;
        memcpy(&bits, &v, 8);
        tds_put(out, 8, 1);
        tds_put(out, bits, 8);
    } else if (form == TRUTH) {
        tds_put(out, *p == '1' ? 0x0101 : 1, 2);
    } else if (form == EXACT) {
        exact(out, p, n, l->targets[at].scale);
    } else if (form == MOMENT) {
        moment(out, p, n);
    } else {
        bool letters = form == SHORT || form == LONG, many = form == LONG || form == MANY_BYTES;
        // Two bytes or twelve in front, no more than two for every byte of UTF-8, and four for the end.
        tds_reserve(out, out->len + n * 2 + 16);
        uint8_t *to = (uint8_t *)out->data + out->len, *body = to + (many ? 12 : 2);
        size_t size = n;
        if (letters) size = widen(body, (const uint8_t *)p, n);
        else if (n) memcpy(body, p, n);
        if (!many) {
            to[0] = (uint8_t)size;
            to[1] = (uint8_t)(size >> 8);
            out->len += 2 + size;
            return;
        }
        // A bulk load only takes long values in parts, of which there is one, or none when the value is empty.
        memset(to, 0xff, 8);
        to[0] = 0xfe;
        if (size) for (int i = 0; i < 4; i++) to[8 + i] = (uint8_t)(size >> (8 * i));
        else body = to + 8;
        memset(body + size, 0, 4);
        out->len = (size_t)(body + size + 4 - (uint8_t *)out->data);
    }
}

static void identity(Session *s, Load *l, bool on, Result *r) {
    Own *own = l->own;
    if (!own->numbered) return;
    Buf out = { 0 };
    buf_say(&out, "SET IDENTITY_INSERT ");
    buf_say(&out, l->table);
    buf_add(&out, on ? " ON" : " OFF", on ? 4 : 5);
    run(s, out.data, r);
    free(out.data);
}

static void forget(Load *l) {
    Own *own = l->own;
    if (!own) return;
    free(own->empty);
    free(own->place);
    free(own->held);
    free(own->head.data);
    free(own->bulk.data);
    free(own->ordered.data);
    free(own->match.data);
    free(own);
    l->own = NULL;
}

// DONE, with nothing to say.
static bool last_row(Session *s, Result *r) {
    static const uint8_t done[13] = { 0xfd };
    return sqlserver_rows(s, done, sizeof done, true, r);
}

// Keep the error of the row, unless losing the connection makes the outcome uncertain.
static bool undo(Session *s, Load *l, Result *r) {
    Own *own = l->own;
    if (own && own->sending) {
        // What began has to end before anything else can be said.
        Result *rest = result_new();
        last_row(s, rest);
        result_drop(rest);
        own->sending = false;
    }
    Result *back = result_new();
    bool ok = !s->open || run(s, "ROLLBACK TRANSACTION", back);
    if (ok) { Result *off = result_new(); identity(s, l, false, off); result_drop(off); }
    if (!ok) result_fail(r, back->status, back->error ? back->error : "The import could not be rolled back. Reconnect and check the table.");
    result_drop(back);
    forget(l);
    return ok;
}

static void quoted(Buf *out, const char *text) {
    buf_say(out, "N'");
    for (const char *p = text; *p; p++) { if (*p == '\'') buf_say(out, "'"); buf_add(out, p, 1); }
    buf_say(out, "'");
}

// Which columns may be empty, whether one of them counts by itself, and which ones the table is ordered by.
static bool look(Session *s, Load *l, Result *r) {
    Own *own = l->own;
    Buf *out = &l->space;
    out->len = 0;
    for (uint32_t i = 0; i < l->count; i++) {
        char number[16];
        snprintf(number, sizeof number, "%u, ", i);
        buf_say(out, i ? "), (" : "SELECT ISNULL(c.is_nullable, 1), ISNULL(c.is_identity, 0), ISNULL(k.key_ordinal, 0), ISNULL(k.is_descending_key, 0), "
            "(SELECT COUNT(*) FROM sys.index_columns AS o WHERE o.object_id = c.object_id AND o.index_id = 1 AND o.key_ordinal > 0) FROM (VALUES (");
        buf_say(out, number);
        quoted(out, l->targets[i].name);
    }
    buf_say(out, ")) AS v(i, n) LEFT JOIN sys.columns AS c ON QUOTENAME(c.name) = v.n AND c.object_id = OBJECT_ID(");
    quoted(out, l->table);
    buf_say(out, ") LEFT JOIN sys.index_columns AS k ON k.object_id = c.object_id AND k.column_id = c.column_id AND k.index_id = 1 AND k.key_ordinal > 0 ORDER BY v.i");
    buf_add(out, "", 1);
    Result *said = result_new();
    bool ok = run(s, out->data, said) && said->rows == l->count;
    own->empty = calloc(l->count, sizeof *own->empty);
    own->place = calloc(l->count, sizeof *own->place);
    if (!own->empty || !own->place) abort();
    uint32_t known = 0;
    for (uint32_t i = 0; ok && i < l->count; i++) {
        size_t n;
        const char *empty = result_cell(said, i, 0, &n), *counts = result_cell(said, i, 1, &n);
        own->empty[i] = !empty || *empty != '0';
        if (counts && *counts == '1') own->numbered = true;
        const char *place = result_cell(said, i, 2, &n), *down = result_cell(said, i, 3, &n), *all = result_cell(said, i, 4, &n);
        uint32_t at = place ? (uint32_t)strtoul(place, NULL, 10) : 0;
        if (all) own->keys = (uint32_t)strtoul(all, NULL, 10);
        if (!at || at > MOST_KEYS || l->targets[i].form != WHOLE || own->empty[i]) continue;
        own->place[i] = (uint8_t)at;
        own->down[at - 1] = down && *down == '1';
        known++;
    }
    // Only when all of them are at hand.
    if (known != own->keys || own->keys > MOST_KEYS || own->waits) own->keys = 0;
    if (!ok) result_fail(r, said->status == BQL_OK ? BQL_ERROR : said->status, said->error ? said->error : "SQL Server did not describe this table.");
    result_drop(said);
    return ok;
}

// The waiting values the way the table takes them, or what an UPDATE sets with them.
static uint32_t waiting_values(const Load *l, Buf *out, int which, bool set) {
    uint32_t n = 0;
    for (uint32_t i = 0; i < l->count; i++) {
        const Target *t = &l->targets[i];
        if (which != EVERY && t->key != (which == KEYS)) continue;
        if (n++) buf_say(out, ", ");
        if (set) { buf_say(out, "a."); buf_say(out, t->name); buf_say(out, " = "); }
        const char *pattern = is_shape(t) ? "CASE WHEN b.@ LIKE N'SRID=%;%' THEN ~::STGeomFromText(SUBSTRING(b.@, CHARINDEX(N';', b.@) + 1, 2147483647), "
            "CONVERT(int, SUBSTRING(b.@, 6, CHARINDEX(N';', b.@) - 6))) ELSE ~::Parse(b.@) END" : "b.@";
        for (const char *p = pattern; *p; p++) if (*p == '@') buf_say(out, t->name); else if (*p == '~') buf_say(out, t->type); else buf_add(out, p, 1);
    }
    return n;
}

// What puts the waiting rows into the table, and gives how many of them were new.
static void match_rows(Load *l, Buf *out) {
    if (l->there == THERE_STOP) {
        load_names(l, out, "SET NOCOUNT ON; INSERT INTO ");
        buf_say(out, " SELECT ");
        waiting_values(l, out, EVERY, false);
        buf_say(out, " FROM ");
        load_waiting(l, out);
        buf_say(out, " AS b ORDER BY b." NUMBER "; SELECT 0");
        buf_add(out, "", 1);
        return;
    }
    bool change = l->there == THERE_PUT;
    // Of rows with the same key the last one counts when it changes the table, and otherwise the first one. An empty key is like no other.
    buf_say(out, "SET NOCOUNT ON; DELETE b FROM (SELECT ROW_NUMBER() OVER (PARTITION BY ");
    load_each(l, out, KEYS, ", ", "@");
    buf_say(out, change ? " ORDER BY " NUMBER " DESC) AS n FROM " : " ORDER BY " NUMBER ") AS n FROM ");
    load_waiting(l, out);
    buf_say(out, " WHERE ");
    load_each(l, out, KEYS, " AND ", "@ IS NOT NULL");
    buf_say(out, ") AS b WHERE b.n > 1; ");
    if (change) {
        size_t before = out->len;
        buf_say(out, "UPDATE a SET ");
        if (waiting_values(l, out, OTHERS, true)) {
            buf_say(out, " FROM ");
            buf_say(out, l->table);
            buf_say(out, " AS a WITH (UPDLOCK, SERIALIZABLE) JOIN ");
            load_waiting(l, out);
            buf_say(out, " AS b ON ");
            load_each(l, out, KEYS, " AND ", "a.@ = b.@");
            buf_say(out, "; ");
        } else out->len = before;
    }
    load_names(l, out, "INSERT INTO ");
    buf_say(out, " SELECT ");
    waiting_values(l, out, EVERY, false);
    buf_say(out, " FROM ");
    load_waiting(l, out);
    buf_say(out, " AS b WHERE NOT EXISTS (SELECT 1 FROM ");
    buf_say(out, l->table);
    buf_say(out, " AS a WITH (UPDLOCK, SERIALIZABLE) WHERE ");
    load_each(l, out, KEYS, " AND ", "a.@ = b.@");
    buf_say(out, ") ORDER BY b." NUMBER "; SELECT @@ROWCOUNT");
    buf_add(out, "", 1);
}

static bool begin(Session *s, Load *l, Result *r) {
    if (s->open) {
        result_fail(r, BQL_ERROR, "Commit or roll back before importing.");
        return false;
    }
    Own *own = l->own = calloc(1, sizeof *own);
    if (!own) abort();
    bool waits = l->there != THERE_STOP;
    for (uint32_t i = 0; i < l->count; i++) waits |= is_shape(&l->targets[i]);
    own->waits = waits;
    if (!run(s, "BEGIN TRANSACTION", r)) { forget(l); return false; }
    if (*l->before && !run(s, l->before, r)) { undo(s, l, r); return false; }
    if (waits) {
        Buf *out = &l->space;
        out->len = 0;
        // Read twice, a column keeps its type but is no identity any more. A join with a constant is not enough for that.
        buf_say(out, "SELECT TOP (0) ISNULL(CAST(0 AS bigint), 0) AS " NUMBER ", ");
        for (uint32_t i = 0; i < l->count; i++) {
            if (i) buf_say(out, ", ");
            buf_say(out, is_shape(&l->targets[i]) ? "CAST(NULL AS nvarchar(max)) AS " : "a.");
            buf_say(out, l->targets[i].name);
        }
        buf_say(out, " INTO ");
        load_waiting(l, out);
        buf_say(out, " FROM (SELECT * FROM ");
        buf_say(out, l->table);
        buf_say(out, " UNION ALL SELECT * FROM ");
        buf_say(out, l->table);
        buf_say(out, ") a");
        buf_add(out, "", 1);
        if (!run(s, out->data, r)) { undo(s, l, r); return false; }
    }
    bool ok = look(s, l, r);
    // A bulk load keeps the numbers of the file by itself.
    if (l->there == THERE_COUNT || !waits) own->numbered = false;
    if (ok) { identity(s, l, true, r); ok = r->status == BQL_OK; }
    if (!ok) { undo(s, l, r); return false; }

    buf_say(&own->bulk, "INSERT BULK ");
    if (waits) load_waiting(l, &own->bulk); else buf_say(&own->bulk, l->table);
    buf_say(&own->bulk, waits ? " (" NUMBER " bigint, " : " (");
    tds_put(&own->head, 0x81, 1);
    tds_put(&own->head, l->count + waits, 2);
    if (waits) describe(&own->head, &(Target){ .form = WHOLE, .plain = "bloodql row" }, false);
    for (uint32_t i = 0; i < l->count; i++) {
        const Target *t = &l->targets[i];
        if (i) buf_say(&own->bulk, ", ");
        buf_say(&own->bulk, t->name);
        buf_say(&own->bulk, " ");
        int size = t->form == WHOLE ? whole_size(t) : 0;
        buf_say(&own->bulk, size == 4 ? "int" : size == 2 ? "smallint" : size == 1 ? "tinyint" : announced[t->form]);
        if (t->form == EXACT) {
            char size[32];
            snprintf(size, sizeof size, "(%d, %d)", t->digits, t->scale);
            buf_say(&own->bulk, size);
        }
        describe(&own->head, t, own->empty[i] || is_shape(t));
    }
    // Nothing of what the table asks of its rows is left out. A new table is nobody else's yet, so it may be locked whole.
    buf_say(&own->bulk, waits || *l->before ? ") WITH (TABLOCK, CHECK_CONSTRAINTS, FIRE_TRIGGERS, KEEP_NULLS" : ") WITH (CHECK_CONSTRAINTS, FIRE_TRIGGERS, KEEP_NULLS");
    if (own->keys) {
        buf_add(&own->ordered, own->bulk.data, own->bulk.len);
        for (uint32_t k = 0; k < own->keys; k++) for (uint32_t i = 0; i < l->count; i++) if (own->place[i] == k + 1) {
            buf_say(&own->ordered, k ? ", " : ", ORDER (");
            buf_say(&own->ordered, l->targets[i].name);
            buf_say(&own->ordered, own->down[k] ? " DESC" : " ASC");
        }
        buf_say(&own->ordered, "))");
        buf_add(&own->ordered, "", 1);
    }
    buf_say(&own->bulk, ")");
    buf_add(&own->bulk, "", 1);
    if (waits && l->there != THERE_COUNT) match_rows(l, &own->match);
    return true;
}

// Says that rows follow. Everything that is held may already wait for a match, so what waited before goes first.
static bool announce(Session *s, Load *l, bool ordered, Result *said) {
    Own *own = l->own;
    if (own->waits && l->there != THERE_COUNT) {
        l->space.len = 0;
        buf_say(&l->space, "TRUNCATE TABLE ");
        load_waiting(l, &l->space);
        buf_add(&l->space, "", 1);
        if (!run(s, l->space.data, said)) return false;
    }
    return run(s, ordered ? own->ordered.data : own->bulk.data, said) && sqlserver_rows(s, own->head.data, own->head.len, false, said);
}

static void refused(Session *s, Load *l, Result *said, Result *r) {
    result_fail(r, said->status == BQL_OK ? BQL_ERROR : said->status, said->error ? said->error : "SQL Server refused these rows.");
    // A deadlock or a trigger may already have ended the transaction. Never retry outside it.
    Result *state = result_new();
    uint64_t usable = 0;
    l->fatal = said->status != BQL_ERROR || !run(s, "SELECT XACT_STATE()", state) || !result_number(state, &usable) || usable != 1;
    result_drop(state);
}

// The server names the value that was there already, as in `The duplicate key value is (97).` The last row with this key
// is one that does not fit, unless it was about another index.
static void guess(Load *l, const char *why) {
    const Own *own = l->own;
    const char *open = why && own->keys == 1 && own->held ? strrchr(why, '(') : NULL;
    char *end = NULL;
    long long key = open ? strtoll(open + 1, &end, 10) : 0;
    if (!open || end == open + 1 || *end != ')') return;
    for (uint32_t i = l->many; i--;) if (own->held[l->from + i] == key) { l->guess = i; return; }
}

// Whether the last row comes behind the one before it, the way the table is ordered.
static bool follows(Own *own, bool first) {
    int64_t way = 0;
    for (uint32_t k = 0; !first && k < own->keys && !way; k++)
        if (own->key[k] != own->before[k]) way = (own->key[k] > own->before[k]) != own->down[k] ? 1 : -1;
    memcpy(own->before, own->key, sizeof own->before);
    return way >= 0;
}

static bool ahead(Session *s, Load *l, Result *r) {
    Own *own = l->own;
    bool first = l->held == l->sent + 1;
    if (first) { own->climbs = own->keys && !own->loose; own->stuck = false; }
    if (own->climbs && !follows(own, first)) {
        own->climbs = false;
        if (own->sending && own->told) {
            // The rows before this one kept their word. They are finished, and the others follow without one.
            own->loose = true;
            own->sending = false;
            uint32_t good = l->held - 1;
            Result *said = result_new();
            bool ok = sqlserver_rows(s, l->rows.data + own->out, l->starts[good] - own->out, false, said) && last_row(s, said);
            if (ok) { l->in += good - l->sent; l->sent = good; s->seen_rows = l->in; }
            else { l->fatal = false; refused(s, l, said, r); }
            result_drop(said);
            if (!ok && l->fatal) return false;
            // Which row it was comes out when all of them are sent again.
            if (!ok) { result_forget(r); own->stuck = true; }
        }
    }
    size_t from = own->sending ? own->out : l->starts[l->sent];
    if (own->stuck || l->rows.len - from < AHEAD) return true;
    Result *said = result_new();
    bool ok = true;
    if (!own->sending) {
        own->told = own->climbs;
        own->sending = ok = announce(s, l, own->told, said);
        own->out = from;
        // The usual way says what is wrong.
        if (!ok && said->status == BQL_ERROR) { own->stuck = true; result_drop(said); return true; }
    }
    ok = ok && sqlserver_rows(s, l->rows.data + own->out, l->rows.len - own->out, false, said);
    own->out = l->rows.len;
    if (!ok) {
        own->sending = false;
        result_fail(r, said->status, said->error ? said->error : "The connection to SQL Server ended.");
    }
    result_drop(said);
    return ok;
}

static bool send_rows(Session *s, Load *l, Result *r) {
    Own *own = l->own;
    size_t from = own->sending ? own->out : l->starts[l->from], end = l->starts[l->from + l->many];
    Result *said = result_new();
    bool ok = own->sending || announce(s, l, false, said);
    own->sending = false;
    ok = ok && sqlserver_rows(s, l->rows.data + from, end - from, false, said) && last_row(s, said);
    if (ok && own->waits && l->there != THERE_COUNT) {
        uint64_t fresh = 0;
        result_drop(said);
        said = result_new();
        ok = run(s, own->match.data, said) && result_number(said, &fresh);
        if (ok) l->fresh += fresh;
    }
    if (!ok) { refused(s, l, said, r); guess(l, said->error); }
    result_drop(said);
    return ok;
}

static bool finish(Session *s, Load *l, Result *r, bool keep) {
    if (!keep) return undo(s, l, r);
    identity(s, l, false, r);
    // The session may stay open for the next file.
    if (r->status == BQL_OK && ((Own *)l->own)->waits) {
        l->space.len = 0;
        buf_say(&l->space, "DROP TABLE ");
        load_waiting(l, &l->space);
        buf_add(&l->space, "", 1);
        run(s, l->space.data, r);
    }
    if (r->status == BQL_OK && run(s, "COMMIT TRANSACTION", r)) { forget(l); return true; }
    undo(s, l, r);
    return false;
}

const Loader sqlserver_loader = { .bytes = 12 << 20, .rows = 100000, .begin = begin, .ahead = ahead, .send = send_rows, .end = finish,
                                  .statement = sqlserver_statement };
