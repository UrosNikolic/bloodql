// Parquet files. Rows are kept until there are enough for a group, then written column by column.
#include "flow.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { GROUP_BYTES = 32 << 20, GROUP_ROWS = 1 << 20, PAGE_BYTES = 1 << 20 };
enum { AS_TEXT, AS_BYTES, AS_BOOL, AS_WHOLE, AS_COUNT, AS_REAL, AS_DATE, AS_STAMP, AS_MOMENT, AS_DECIMAL };
// What the file calls them.
enum { T_BOOL = 0, T_INT32 = 1, T_INT64 = 2, T_DOUBLE = 5, T_BYTES = 6, T_FIXED = 7 };

typedef struct { uint64_t at, plain, packed; uint64_t values; } Chunk;
typedef struct { char *name; Buf text; int as, digits, scale; } Column;
typedef struct { Chunk *chunks; uint64_t rows; } Group;

typedef struct {
    Column *columns;
    Group *groups;
    uint32_t count;
    uint64_t rows, done, bytes;
    Buf page, body;
    bool decided;
} Parquet;

// ---- the small language the file's own description is written in

typedef struct { Buf *out; int last[8], deep; } Thrift;

static void vary(Buf *o, uint64_t v) {
    uint8_t b[10];
    size_t n = 0;
    for (; v > 127; v >>= 7) b[n++] = (uint8_t)(v | 128);
    b[n++] = (uint8_t)v;
    buf_add(o, b, n);
}

static void field(Thrift *t, int id, int type) {
    uint8_t head = (uint8_t)((id - t->last[t->deep]) << 4 | type);
    buf_add(t->out, &head, 1);
    t->last[t->deep] = id;
}

static void zigzag(Thrift *t, int64_t v) { vary(t->out, (uint64_t)v << 1 ^ (uint64_t)(v >> 63)); }
static void small(Thrift *t, int id, int32_t v) { field(t, id, 5); zigzag(t, v); }
static void large(Thrift *t, int id, uint64_t v) { field(t, id, 6); zigzag(t, (int64_t)v); }
static void yes(Thrift *t, int id, bool v) { field(t, id, v ? 1 : 2); }
static void said(Thrift *t, const char *text) { vary(t->out, strlen(text)); buf_say(t->out, text); }
static void list(Thrift *t, int id, int type, uint32_t n) {
    field(t, id, 9);
    uint8_t head = (uint8_t)((n < 15 ? n : 15) << 4 | (uint32_t)type);
    buf_add(t->out, &head, 1);
    if (n >= 15) vary(t->out, n);
}
static void inside(Thrift *t) { t->last[++t->deep] = 0; }
static void open_struct(Thrift *t, int id) { field(t, id, 12); inside(t); }
static void close_struct(Thrift *t) { buf_add(t->out, "", 1); t->deep--; }

// ---- columns

static int first_guess(int kind, const char *type) {
    switch (kind) {
    case KIND_WHOLE: return strstr(type, "unsigned") || strcasestr(type, "uint64") ? AS_COUNT : AS_WHOLE;
    case KIND_REAL: return AS_REAL;
    case KIND_EXACT: return AS_DECIMAL;
    case KIND_BOOL: return AS_BOOL;
    case KIND_DATE: return AS_DATE;
    case KIND_STAMP: return AS_STAMP;
    case KIND_MOMENT: return AS_MOMENT;
    case KIND_BYTES: return AS_BYTES;
    // JSON is text too. Some programs take the type for JSON to mean objects only, and refuse a file with a list in it.
    default: return AS_TEXT;
    }
}

// Reads "(12,2)" in a type. Without it the size is not known.
static void sizes(Column *c, const char *type) {
    const char *at = strchr(type, '(');
    while (at && at[1] && !(at[1] >= '0' && at[1] <= '9')) at = strchr(at + 1, '(');
    c->digits = 0;
    c->scale = 0;
    if (!at) return;
    char *end;
    c->digits = (int)strtol(at + 1, &end, 10);
    if (*end == ',') c->scale = (int)strtol(end + 1, NULL, 10);
    if (c->digits < 1 || c->digits > 38 || c->scale < 0 || c->scale > c->digits) c->digits = c->scale = 0;
}

static bool parquet_begin(Flow *f, const Result *r) {
    (void)r;
    Parquet *p = calloc(1, sizeof *p);
    if (!p || !(p->columns = calloc(f->columns ? f->columns : 1, sizeof *p->columns))) abort();
    f->own = p;
    if (!f->columns) return flow_fail(f, "There are no columns to write.");
    for (uint32_t i = 0; i < f->columns; i++) {
        Column *c = &p->columns[i];
        int twins = 1;
        for (uint32_t k = 0; k < i; k++) twins += strcmp(f->names[k], f->names[i]) == 0;
        size_t n = strlen(f->names[i]) + 16;
        c->name = malloc(n);
        if (!c->name) abort();
        if (twins > 1) snprintf(c->name, n, "%s_%d", f->names[i], twins); else snprintf(c->name, n, "%s", f->names[i]);
        c->as = first_guess(f->kinds[i], f->types[i]);
        // SQLite keeps such numbers as ordinary ones, whatever the column says.
        if (c->as == AS_DECIMAL && f->engine == 's') c->as = AS_REAL;
        if (c->as == AS_DECIMAL) sizes(c, f->types[i]);
    }
    buf_say(&f->out, "PAR1");
    return true;
}

static uint8_t nibble(char c) { return (uint8_t)(c <= '9' ? c - '0' : (c | 32) - 'a' + 10); }

// Bytes are shown as \x01, 0x01 or x'01'. Anything else is taken as it is.
static void bytes_of(Buf *o, const char *p, size_t n) {
    size_t from = 0, to = n;
    if (n >= 2 && ((p[0] == '\\' && p[1] == 'x') || (p[0] == '0' && p[1] == 'x'))) from = 2;
    else if (n >= 3 && p[0] == 'x' && p[1] == '\'' && p[n - 1] == '\'') { from = 2; to = n - 1; }
    bool hex = from && (to - from) % 2 == 0;
    for (size_t i = from; hex && i < to; i++) hex = strchr("0123456789abcdefABCDEF", p[i]) && p[i];
    if (!hex) { buf_add(o, p, n); return; }
    for (size_t i = from; i < to; i += 2) { uint8_t b = (uint8_t)(nibble(p[i]) << 4 | nibble(p[i + 1])); buf_add(o, &b, 1); }
}

// How many digits a number has before and after the point.
static bool measure(const char *p, size_t n, int *before, int *after) {
    *before = *after = 0;
    size_t i = n && p[0] == '-' ? 1 : 0;
    if (i == n) return false;
    bool begun = false;
    for (; i < n && p[i] != '.'; i++) {
        if (p[i] < '0' || p[i] > '9') return false;
        begun |= p[i] != '0';
        *before += begun;
    }
    if (i < n) for (i++; i < n; i++) { if (p[i] < '0' || p[i] > '9') return false; ++*after; }
    return true;
}

static bool decimal(const Column *c, const char *p, size_t n, uint8_t out[16]) {
    int before, after;
    if (!measure(p, n, &before, &after)) return false;
    while (after > c->scale && n && p[n - 1] == '0') { n--; after--; }
    if (after > c->scale || before > c->digits - c->scale) return false;
    unsigned __int128 v = 0;
    for (size_t i = 0; i < n; i++) if (p[i] >= '0' && p[i] <= '9') v = v * 10 + (unsigned)(p[i] - '0');
    for (; after < c->scale; after++) v *= 10;
    if (p[0] == '-') v = -v;
    for (int i = 15; i >= 0; i--) { out[i] = (uint8_t)v; v >>= 8; }
    return true;
}

// Turns one text into what the column holds, or says that it does not fit.
static bool turn(const Column *c, const char *p, size_t n, Buf *o) {
    char *end;
    switch (c->as) {
    case AS_TEXT: case AS_BYTES: {
        size_t at = o->len;
        uint32_t size = 0;
        buf_add(o, &size, 4);
        if (c->as == AS_BYTES) bytes_of(o, p, n); else buf_add(o, p, n);
        size = (uint32_t)(o->len - at - 4);
        memcpy(o->data + at, &size, 4);
        return true;
    }
    case AS_WHOLE: {
        errno = 0;
        int64_t v = strtoll(p, &end, 10);
        if (!n || end != p + n || errno) return false;
        buf_add(o, &v, 8);
        return true;
    }
    case AS_COUNT: {
        errno = 0;
        uint64_t v = strtoull(p, &end, 10);
        if (!n || end != p + n || errno || *p == '-') return false;
        buf_add(o, &v, 8);
        return true;
    }
    case AS_REAL: {
        double v = strtod(p, &end);
        if (!n || end != p + n) return false;
        buf_add(o, &v, 8);
        return true;
    }
    case AS_DATE: {
        int64_t days;
        size_t used;
        if (!read_date(p, n, &days, &used) || used != n) return false;
        int32_t v = (int32_t)days;
        buf_add(o, &v, 4);
        return true;
    }
    case AS_STAMP: case AS_MOMENT: {
        int64_t v;
        bool zone;
        if (!read_stamp(p, n, &v, &zone) || zone != (c->as == AS_MOMENT)) return false;
        buf_add(o, &v, 8);
        return true;
    }
    case AS_DECIMAL: {
        uint8_t v[16];
        if (!decimal(c, p, n, v)) return false;
        buf_add(o, v, 16);
        return true;
    }
    default: return false;
    }
}

// Each value is kept as its length plus one, or zero for null, and then its text and a zero.
static const char *next(const char **at, size_t *n) {
    uint32_t size;
    memcpy(&size, *at, 4);
    const char *p = *at + 4;
    *at = p + (size ? size : 0);
    *n = size ? size - 1 : 0;
    return size ? p : NULL;
}

static bool truth(const char *p, size_t n, bool *v) {
    *v = n && (*p == 't' || *p == '1');
    return (n == 1 && strchr("tf01", *p)) || (n == 4 && !memcmp(p, "true", 4)) || (n == 5 && !memcmp(p, "false", 5));
}

// With the first rows at hand it is decided what every column is. What does not fit its type stays text.
static void decide(Flow *f, Parquet *p, bool all) {
    p->decided = true;
    char loose[120] = "";
    for (uint32_t i = 0; i < f->columns; i++) {
        Column *c = &p->columns[i];
        const char *at = c->text.data;
        size_t n;
        if (c->as == AS_DECIMAL && !c->digits) {
            int most = 0, scale = 0;
            bool fits = all;
            for (uint64_t y = 0; y < p->rows && fits; y++) {
                const char *v = next(&at, &n);
                int before, after;
                if (!v) continue;
                fits = measure(v, n, &before, &after);
                if (before > most) most = before;
                if (after > scale) scale = after;
            }
            if (fits && most + scale <= 38) { c->digits = 38; c->scale = scale; }
            else {
                c->as = AS_TEXT;
                if (!*loose) snprintf(loose, sizeof loose, "%.80s", c->name);
            }
            continue;
        }
        if (c->as == AS_TEXT || c->as == AS_BYTES) continue;
        Buf junk = { 0 };
        for (uint64_t y = 0; y < p->rows; y++) {
            const char *v = next(&at, &n);
            bool b;
            junk.len = 0;
            if (v && !(c->as == AS_BOOL ? truth(v, n, &b) : turn(c, v, n, &junk))) { c->as = AS_TEXT; break; }
        }
        free(junk.data);
    }
    if (*loose) {
        char note[240];
        snprintf(note, sizeof note, "The database does not say how many digits \"%s\" can have, so it is kept as text.", loose);
        free(f->note);
        f->note = copy_text(note);
    }
}

static void page_out(Flow *f, Parquet *p, Chunk *k, uint32_t values, const uint8_t *there, bool gaps) {
    // First which values are missing, then the values.
    Buf *b = &p->body;
    b->len = 0;
    uint32_t size = 0;
    buf_add(b, &size, 4);
    if (gaps) {
        uint32_t eights = (values + 7) / 8;
        vary(b, (uint64_t)eights << 1 | 1);
        buf_add(b, there, eights);
    } else { vary(b, (uint64_t)values << 1); buf_add(b, "\1", 1); }
    size = (uint32_t)b->len - 4;
    memcpy(b->data, &size, 4);
    buf_add(b, p->page.data, p->page.len);
    Buf packed = { 0 };
    snappy_pack(&packed, (const uint8_t *)b->data, b->len);
    size_t before = f->out.len;
    Thrift t = { .out = &f->out };
    small(&t, 1, 0);
    small(&t, 2, (int32_t)b->len);
    small(&t, 3, (int32_t)packed.len);
    open_struct(&t, 5);
    small(&t, 1, (int32_t)values);
    small(&t, 2, 0);
    small(&t, 3, 3);
    small(&t, 4, 3);
    close_struct(&t);
    buf_add(&f->out, "", 1);
    size_t head = f->out.len - before;
    buf_add(&f->out, packed.data, packed.len);
    k->plain += head + b->len;
    k->packed += head + packed.len;
    k->values += values;
    free(packed.data);
    p->page.len = 0;
}

static bool group_out(Flow *f, Parquet *p, bool last) {
    if (!p->decided) decide(f, p, last);
    if (!p->rows) return true;
    p->groups = realloc(p->groups, (p->count + 1) * sizeof *p->groups);
    if (!p->groups) abort();
    Group *g = &p->groups[p->count++];
    g->rows = p->rows;
    g->chunks = calloc(f->columns, sizeof *g->chunks);
    uint8_t *there = malloc(p->rows / 8 + 1);
    if (!g->chunks || !there) abort();
    bool ok = true;
    for (uint32_t i = 0; i < f->columns && ok; i++) {
        Column *c = &p->columns[i];
        Chunk *k = &g->chunks[i];
        k->at = f->written + f->out.len;
        const char *at = c->text.data;
        uint32_t values = 0, bits = 0;
        bool gaps = false;
        memset(there, 0, p->rows / 8 + 1);
        p->page.len = 0;
        for (uint64_t y = 0; y < p->rows; y++) {
            size_t n;
            const char *v = next(&at, &n);
            if (v) {
                bool fits, b = false;
                there[values / 8] |= (uint8_t)(1u << values % 8);
                if (c->as == AS_BOOL) {
                    fits = truth(v, n, &b);
                    if (bits % 8 == 0) buf_add(&p->page, "", 1);
                    if (b) p->page.data[p->page.len - 1] |= (char)(1 << bits % 8);
                    bits++;
                } else fits = turn(c, v, n, &p->page);
                if (!fits) {
                    static const char *const kinds[] = { "text", "bytes", "true or false", "a whole number", "a whole number", "a number", "a date", "a time", "a time", "a number of that size" };
                    char why[400];
                    snprintf(why, sizeof why, "Row %llu has \"%.*s\" in \"%.80s\", which is not %s. Parquet keeps one kind of value in a column, so cast this one to text in a query and export that.",
                        (unsigned long long)(p->done + y + 1), n > 60 ? 60 : (int)n, v, c->name, kinds[c->as]);
                    ok = flow_fail(f, why);
                    break;
                }
            } else gaps = true;
            values++;
            if (p->page.len >= PAGE_BYTES || y + 1 == p->rows) {
                page_out(f, p, k, values, there, gaps);
                memset(there, 0, p->rows / 8 + 1);
                values = bits = 0;
                gaps = false;
                if (!(ok = flow_push(f))) break;
            }
        }
        c->text.len = 0;
    }
    free(there);
    p->done += p->rows;
    p->rows = p->bytes = 0;
    return ok;
}

static bool parquet_row(Flow *f, const Result *r) {
    (void)r;
    Parquet *p = f->own;
    for (uint32_t i = 0; i < f->columns; i++) {
        const Cell *c = &f->cells[i];
        if (!c->null && c->len >= 1u << 30) return flow_fail(f, "A value is larger than Parquet can hold here.");
        uint32_t size = c->null ? 0 : (uint32_t)c->len + 1;
        buf_add(&p->columns[i].text, &size, 4);
        // The zero at the end stops the functions that read numbers.
        if (size) { buf_add(&p->columns[i].text, c->data, c->len); buf_add(&p->columns[i].text, "", 1); }
        p->bytes += size + 4;
    }
    p->rows++;
    return p->bytes < GROUP_BYTES && p->rows < GROUP_ROWS ? true : group_out(f, p, false);
}

static bool parquet_end(Flow *f, const Result *r) {
    (void)r;
    static const uint8_t types[] = { T_BYTES, T_BYTES, T_BOOL, T_INT64, T_INT64, T_DOUBLE, T_INT32, T_INT64, T_INT64, T_FIXED };
    Parquet *p = f->own;
    if (!group_out(f, p, true)) return false;
    uint64_t from = f->written + f->out.len;
    Thrift t = { .out = &f->out };
    small(&t, 1, 2);
    list(&t, 2, 12, f->columns + 1);
    inside(&t);
    field(&t, 4, 8); said(&t, "rows");
    small(&t, 5, (int32_t)f->columns);
    close_struct(&t);
    for (uint32_t i = 0; i < f->columns; i++) {
        const Column *c = &p->columns[i];
        inside(&t);
        small(&t, 1, types[c->as]);
        if (c->as == AS_DECIMAL) small(&t, 2, 16);
        small(&t, 3, 1);
        field(&t, 4, 8); said(&t, c->name);
        // An older way to say what the values mean, and then the newer one.
        int old = c->as == AS_TEXT ? 0 : c->as == AS_COUNT ? 14 : c->as == AS_DATE ? 6 : c->as == AS_MOMENT ? 10 : c->as == AS_DECIMAL ? 5 : -1;
        if (old >= 0) small(&t, 6, old);
        if (c->as == AS_DECIMAL) { small(&t, 7, c->scale); small(&t, 8, c->digits); }
        if (old >= 0 || c->as == AS_STAMP) {
            open_struct(&t, 10);
            open_struct(&t, c->as == AS_TEXT ? 1 : c->as == AS_COUNT ? 10 : c->as == AS_DATE ? 6 : c->as == AS_DECIMAL ? 5 : 8);
            if (c->as == AS_DECIMAL) { small(&t, 1, c->scale); small(&t, 2, c->digits); }
            if (c->as == AS_COUNT) { field(&t, 1, 3); buf_add(&f->out, "\x40", 1); yes(&t, 2, false); }
            if (c->as == AS_STAMP || c->as == AS_MOMENT) { yes(&t, 1, c->as == AS_MOMENT); open_struct(&t, 2); open_struct(&t, 2); close_struct(&t); close_struct(&t); }
            close_struct(&t);
            close_struct(&t);
        }
        close_struct(&t);
    }
    large(&t, 3, p->done);
    list(&t, 4, 12, p->count);
    for (uint32_t g = 0; g < p->count; g++) {
        const Group *group = &p->groups[g];
        uint64_t plain = 0;
        inside(&t);
        list(&t, 1, 12, f->columns);
        for (uint32_t i = 0; i < f->columns; i++) {
            const Chunk *k = &group->chunks[i];
            plain += k->plain;
            inside(&t);
            large(&t, 2, k->at);
            open_struct(&t, 3);
            small(&t, 1, types[p->columns[i].as]);
            list(&t, 2, 5, 2); zigzag(&t, 0); zigzag(&t, 3);
            list(&t, 3, 8, 1); said(&t, p->columns[i].name);
            small(&t, 4, 1);
            large(&t, 5, k->values);
            large(&t, 6, k->plain);
            large(&t, 7, k->packed);
            large(&t, 9, k->at);
            close_struct(&t);
            close_struct(&t);
        }
        large(&t, 2, plain);
        large(&t, 3, group->rows);
        close_struct(&t);
    }
    field(&t, 6, 8); said(&t, "BloodQL");
    buf_add(&f->out, "", 1);
    uint32_t size = (uint32_t)(f->written + f->out.len - from);
    buf_add(&f->out, &size, 4);
    buf_say(&f->out, "PAR1");
    return true;
}

static void parquet_drop(Flow *f) {
    Parquet *p = f->own;
    if (!p) return;
    for (uint32_t i = 0; i < f->columns; i++) { free(p->columns[i].name); free(p->columns[i].text.data); }
    for (uint32_t i = 0; i < p->count; i++) free(p->groups[i].chunks);
    free(p->columns);
    free(p->groups);
    free(p->page.data);
    free(p->body.data);
    free(p);
    f->own = NULL;
}

const Form parquet_form = { parquet_begin, parquet_row, parquet_end, parquet_drop };
