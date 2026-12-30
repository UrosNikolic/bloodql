// Takes rows out of a file, turns every value into what its column holds, and sends them in large blocks. A row that
// does not fit is found, by the server's own word for it or by halving, and listed with its line.
#include "load.h"
#include "cross.h"
#include "vector.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// So many rows that do not fit are listed. The rest are only counted.
enum { MOST_BAD = 100000, MOST_BAD_STOPPING = 1000, MOST_SHOWN = 300 };

static void bad_row(Load *l, uint64_t line, char *key, const char *column, const char *value, size_t n, const char *problem) {
    if (l->bads >= MOST_BAD) { free(key); return; }
    if (l->bads == l->bad_room) {
        l->bad_room = l->bad_room ? l->bad_room * 2 : 64;
        l->bad = realloc(l->bad, l->bad_room * sizeof *l->bad);
        if (!l->bad) abort();
    }
    bool cut = n > MOST_SHOWN;
    if (cut) { n = MOST_SHOWN; while (n && ((uint8_t)value[n] & 0xC0) == 0x80) n--; }
    char *shown = value ? malloc(n + 4) : NULL;
    if (shown) { memcpy(shown, value, n); memcpy(shown + n, cut ? "\xE2\x80\xA6" : "", cut ? 4 : 1); }
    l->bad[l->bads] = (Bad){ line, (uint32_t)l->bads, column, shown, copy_text(problem), key };
    l->bads++;
}

// The key of the row at hand, for a copy of a table that has one.
static const Cell *key_cell(const Load *l) { return l->tells >= 0 && l->tells < l->src->count && !l->src->cells[l->tells].null ? &l->src->cells[l->tells] : NULL; }

static char *text_of(const char *p, size_t n) {
    char *out = malloc(n + 1);
    if (!out) abort();
    memcpy(out, p, n);
    out[n] = 0;
    return out;
}

static char *key_here(const Load *l) { const Cell *c = key_cell(l); return c ? text_of(c->data, c->len) : NULL; }

static int by_line(const void *a, const void *b) {
    const Bad *x = a, *y = b;
    return x->line != y->line ? x->line < y->line ? -1 : 1 : x->order < y->order ? -1 : x->order > y->order;
}

// ---- values, the way each server takes them

enum { AS_NULL = LOAD_NULL, AS_TEXT = LOAD_TEXT, AS_BYTES = LOAD_BYTES, AS_NUMBER = LOAD_NUMBER, AS_LIST = LOAD_LIST };

static void escaped(Buf *o, const char *p, size_t n) {
    buf_room(o, n * 2 + 1);
    char *to = o->data + o->len;
    for (size_t i = 0; i < n; i++) {
        char c = p[i], as = c == '\\' ? '\\' : c == '\n' ? 'n' : c == '\t' ? 't' : c == '\r' ? 'r' : c == 0 ? '0' : 0;
        if (as) { *to++ = '\\'; *to++ = as; } else *to++ = c;
    }
    o->len = (size_t)(to - o->data);
}

// ClickHouse reads a list by its own rules, in which a backslash already means what it says.
static void on_one_line(Buf *o, const char *p, size_t n) {
    for (size_t i = 0; i < n; i++) {
        const char *as = p[i] == '\n' ? "\\n" : p[i] == '\t' ? "\\t" : p[i] == '\r' ? "\\r" : p[i] == 0 ? "\\0" : NULL;
        if (as) buf_add(o, as, 2); else buf_add(o, p + i, 1);
    }
}

static void hex(Buf *o, const char *p, size_t n) {
    static const char letters[] = "0123456789abcdef";
    buf_room(o, n * 2 + 1);
    for (size_t i = 0; i < n; i++) { o->data[o->len++] = letters[(uint8_t)p[i] >> 4]; o->data[o->len++] = letters[p[i] & 15]; }
}

static void put(Load *l, uint32_t at, int as, const char *p, size_t n) {
    Buf *o = &l->rows;
    if (l->way->put) { l->way->put(l, at, as, p, n); return; }
    if (l->engine == 's' || l->engine == 'r' || l->engine == 'd') {
        // SQLite and DuckDB get the values themselves, and Trino one column after the other, so they are only kept until then.
        uint8_t head[9] = { (uint8_t)as };
        uint64_t len = n;
        memcpy(head + 1, &len, 8);
        buf_add(o, head, 9);
        buf_add(o, p, n);
        return;
    }
    if (l->engine == 't') { sqlserver_put(l, at, as == AS_NULL, p, n); return; }
    if (l->engine == 'm') {
        buf_add(o, at ? "," : "(", 1);
        if (as == AS_NULL) buf_add(o, "NULL", 4);
        else if (as == AS_NUMBER) buf_add(o, p, n);
        else if (as == AS_BYTES) { buf_add(o, "x'", 2); hex(o, p, n); buf_add(o, "'", 1); }
        else {
            buf_add(o, "'", 1);
            buf_room(o, n * 2 + 1);
            char *to = o->data + o->len;
            for (size_t i = 0; i < n; i++) { if (p[i] == '\'' || p[i] == '\\') *to++ = '\\'; if (p[i] == 0) { *to++ = '\\'; *to++ = '0'; } else *to++ = p[i]; }
            o->len = (size_t)(to - o->data);
            buf_add(o, "'", 1);
        }
        if (at + 1 == l->count) buf_add(o, "),", 2);
        return;
    }
    if (at) buf_add(o, "\t", 1);
    if (as == AS_NULL) buf_add(o, "\\N", 2);
    else if (as == AS_NUMBER) buf_add(o, p, n);
    else if (as == AS_BYTES && l->engine == 'p') { buf_add(o, "\\\\x", 3); hex(o, p, n); }
    else if (as == AS_LIST && l->engine == 'c') on_one_line(o, p, n);
    else escaped(o, p, n);
    if (at + 1 == l->count) buf_add(o, "\n", 1);
}

void load_put(Load *l, uint32_t at, int as, const char *p, size_t n) { put(l, at, as, p, n); }

typedef struct { const char *p; size_t n; } Part;

// The type inside another one of ClickHouse, such as `String` in `Array(String)`. Names inside a tuple are left out.
static Part inside(Part of, uint32_t at) {
    const char *p = memchr(of.p, '(', of.n), *end = of.p + of.n;
    if (!p) return (Part){ "", 0 };
    const char *from = ++p;
    int deep = 0;
    for (; p < end; p++) {
        if (*p == '(') deep++;
        else if ((*p == ')' && deep-- == 0) || (*p == ',' && !deep)) {
            if (at-- == 0) break;
            from = p + 1;
            if (*p == ')') return (Part){ "", 0 };
        }
    }
    while (from < p && *from == ' ') from++;
    if (of.n > 5 && !strncmp(of.p, "Tuple", 5)) for (const char *q = from; q < p && *q != '('; q++) if (*q == ' ') { from = q + 1; break; }
    return (Part){ from, (size_t)(p - from) };
}

// A list of JSON as PostgreSQL or ClickHouse writes one. Where they differ, `c` is ClickHouse, whose types tell a tuple from a list.
static const char *list_out(Buf *o, const char *p, const char *end, bool c, Part type, int deep) {
    while (p < end && isspace((unsigned char)*p)) p++;
    const char *stop = json_over(p, end, 0);
    if (!stop || deep > 40) return end;
    while (c && (!strncmp(type.p, "Nullable(", 9) || !strncmp(type.p, "LowCardinality(", 15))) type = inside(type, 0);
    bool tuple = c && !strncmp(type.p, "Tuple", 5), written = c && !strncmp(type.p, "String", 6);
    if (!written && (*p == '[' || (*p == '{' && c))) {
        bool map = *p == '{' && !tuple;
        const char *marks = tuple ? "()" : map || !c ? "{}" : "[]";
        uint32_t at = 0;
        bool names = *p == '{';
        buf_add(o, marks, 1);
        for (p++;;) {
            while (p < stop && (isspace((unsigned char)*p) || *p == ',')) p++;
            if (p >= stop - 1) break;
            if (at) buf_add(o, ",", 1);
            if (names) {
                if (map) p = list_out(o, p, stop - 1, c, inside(type, 0), deep + 1); else p = json_over(p, stop - 1, 0);
                while (p && p < stop && (isspace((unsigned char)*p) || *p == ':')) p++;
                if (!p) return end;
                if (map) buf_add(o, ":", 1);
            }
            p = list_out(o, p, stop - 1, c, c ? inside(type, map ? 1 : tuple ? at : 0) : type, deep + 1);
            at++;
        }
        if (tuple && at == 1) buf_add(o, ",", 1);
        buf_add(o, marks + 1, 1);
    } else if (*p == '"' || *p == '{' || *p == '[') {
        Buf plain = { 0 };
        if (*p == '"') json_plain(&plain, p + 1, (size_t)(stop - p) - 2); else buf_add(&plain, p, (size_t)(stop - p));
        // Names in a map of JSON always have quotes, also when they are numbers.
        bool number = c && type.n && (!strncmp(type.p, "Int", 3) || !strncmp(type.p, "UInt", 4) || !strncmp(type.p, "Float", 5) || !strncmp(type.p, "Dec", 3) || !strncmp(type.p, "Bool", 4));
        char quote = c ? '\'' : '"';
        if (!number) buf_add(o, &quote, 1);
        for (size_t i = 0; i < plain.len; i++) { if (plain.data[i] == quote || plain.data[i] == '\\') buf_add(o, "\\", 1); buf_add(o, plain.data + i, 1); }
        if (!number) buf_add(o, &quote, 1);
        free(plain.data);
    } else if (*p == 'n') buf_add(o, "NULL", 4);
    else buf_add(o, p, (size_t)(stop - p));
    return stop;
}

static int nibble(char c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; }

static uint64_t letters_in(const char *p, size_t n) { uint64_t k = 0; for (size_t i = 0; i < n; i++) k += ((uint8_t)p[i] & 0xC0) != 0x80; return k; }

bool good_letters(const uint8_t *p, size_t n) {
    for (size_t i = 0; i < n;) {
        if (p[i] < 0x80) { i++; continue; }
        int more = p[i] >= 0xC2 && p[i] < 0xE0 ? 1 : p[i] >= 0xE0 && p[i] < 0xF0 ? 2 : p[i] >= 0xF0 && p[i] < 0xF5 ? 3 : 0;
        if (!more || i + (size_t)more >= n) return false;
        for (int k = 1; k <= more; k++) if ((p[i + (size_t)k] & 0xC0) != 0x80) return false;
        if ((p[i] == 0xE0 && p[i + 1] < 0xA0) || (p[i] == 0xED && p[i + 1] > 0x9F) || (p[i] == 0xF0 && p[i + 1] < 0x90) || (p[i] == 0xF4 && p[i + 1] > 0x8F)) return false;
        i += (size_t)more + 1;
    }
    return true;
}

// Moves a time with a zone to UTC. `text` is what `read_when` made.
static size_t to_utc(const char *text, char *out) {
    int64_t micros;
    bool zone;
    size_t n = strlen(text), dot = n;
    // More than microseconds stay as they are, since a zone never changes them.
    char clean[48], tail[8] = "";
    for (size_t i = 10; i < n; i++) if (text[i] == '.') dot = i;
    size_t end = dot;
    if (dot < n) for (end = dot + 1; end < n && isdigit((unsigned char)text[end]); end++) {}
    if (end > dot + 7) snprintf(tail, sizeof tail, "%.*s", (int)(end - dot - 7), text + dot + 7);
    snprintf(clean, sizeof clean, "%.*s%s", (int)(end > dot + 7 ? dot + 7 : end), text, text + end);
    if (!read_stamp(clean, strlen(clean), &micros, &zone)) return 0;
    int64_t day = 86400000000, days = micros / day, part = micros % day;
    if (part < 0) { part += day; days--; }
    int64_t z = days + 719468, era = (z >= 0 ? z : z - 146096) / 146097, doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    int d = (int)(doy - (153 * mp + 2) / 5 + 1), m = (int)(mp < 10 ? mp + 3 : mp - 9), y = (int)(yoe + era * 400 + (m <= 2));
    int64_t sec = part / 1000000;
    int k = snprintf(out, 48, "%04d-%02d-%02d %02d:%02d:%02d", y, m, d, (int)(sec / 3600), (int)(sec / 60 % 60), (int)(sec % 60));
    if (dot < n) k += snprintf(out + k, 48 - (size_t)k, ".%06d%s", (int)(part % 1000000), tail);
    return (size_t)k;
}

// Writes a number such as 1.5e20 with all of its digits, or gives 0 when there is no room for them.
static size_t in_digits(char *text, size_t n, size_t room) {
    char digits[128], out[128];
    size_t count = 0, at = 0, i = *text == '-';
    long point = 0;
    bool behind = false;
    for (; i < n && (text[i] | 32) != 'e'; i++) {
        if (text[i] == '.') { behind = true; continue; }
        if (!isdigit((unsigned char)text[i]) || count == sizeof digits) return 0;
        digits[count++] = text[i];
        point += !behind;
    }
    long power = 0;
    bool less = i + 1 < n && text[i + 1] == '-';
    for (i += 1 + (i + 1 < n && (text[i + 1] == '-' || text[i + 1] == '+')); i < n; i++) if (power < 100000) power = power * 10 + (text[i] - '0');
    // Zeros around the number are not its digits.
    size_t from = 0;
    while (from < count && digits[from] == '0') { from++; point--; }
    while (count > from && digits[count - 1] == '0') count--;
    if (from == count) { *text = '0'; return 1; }
    point += less ? -power : power;
    if (point > 50 || point < -50 || count - from > 50) return 0;
    if (*text == '-') out[at++] = '-';
    if (point <= 0) out[at++] = '0';
    for (long k = 0; k < point; k++) out[at++] = from < count ? digits[from++] : '0';
    if (from < count) {
        out[at++] = '.';
        for (; point < 0; point++) out[at++] = '0';
        while (from < count) out[at++] = digits[from++];
    }
    if (at >= room) return 0;
    memcpy(text, out, at);
    return at;
}

// What a text column gets in a new table of SQL Server when there are rows that nobody looked at. It is much quicker to load than
// one with room for any text, see `sqlserver_text` in intake.blood, and becomes such a one when a longer text turns up.
#define SHORT_TEXT "nvarchar(4000)"
#define LONG_TEXT "nvarchar(max)"

static bool widens(const Load *l, const Target *t) { return l->engine == 't' && l->before && *l->before && !t->required && !strcasecmp(t->type, SHORT_TEXT); }

// Days that Postgres has and others do not. They never end, come before the year one, or have a year of more than four
// digits. SQLite has only text for a day, so it keeps them as they are.
static bool far_day(const char *p, size_t n, int *kind) {
    if ((n == 8 && !strncasecmp(p, "infinity", 8)) || (n == 9 && !strncasecmp(p, "-infinity", 9))) { *kind = KIND_DATE; return true; }
    size_t digits = 0;
    while (digits < n && isdigit((unsigned char)p[digits])) digits++;
    bool before = n > 3 && !strncasecmp(p + n - 3, " bc", 3);
    if (before) n -= 3;
    if (digits < 4 || digits > 6 || n <= digits || p[digits] != '-' || n - digits > 40 || !(before || digits > 4)) return false;
    // The rest is like any other day. The year 2000 has all of them.
    char near[48], out[48];
    memcpy(near, "2000", 4);
    memcpy(near + 4, p + digits, n - digits);
    return read_when(near, n - digits + 4, ORDER_YEAR, kind, out);
}

// Writes one value down for the server, or says why it does not fit.
static const char *fit(Load *l, uint32_t at, const Target *t, const Cell *c, char *why, size_t room) {
    if (l->way->fit) {
        bool mine;
        const char *no = l->way->fit(l, at, t, c, &mine, why, room);
        if (no || mine) return no;
    }
    Source *s = l->src;
    bool json = s->form == FORM_JSON || s->form == FORM_LINES, text = t->kind == KIND_TEXT;
    const char *p = c ? c->data : "";
    size_t n = c ? c->len : 0;
    bool null = !c || c->null;
    if (!null && !text && t->kind != KIND_BYTES && !(t->kind == KIND_JSON && json && !c->raw && t->order == TEXT_IS_TEXT)) {
        while (n && (*p == ' ' || *p == '\t')) { p++; n--; }
        while (n && (p[n - 1] == ' ' || p[n - 1] == '\t')) n--;
        null = n == 0;
    }
    if (null) {
        if (!t->required) { put(l, at, AS_NULL, NULL, 0); return NULL; }
        // A CSV often has no quotes around an empty text either.
        if (c && text && (s->form == FORM_CSV || s->form == FORM_TSV)) { put(l, at, AS_TEXT, "", 0); return NULL; }
        return "This column needs a value.";
    }
    char small[128];
    switch (t->kind) {
        case KIND_WHOLE: case KIND_EXACT: case KIND_REAL: {
            if (n > 100) {
                if (l->engine == 't' && t->digits && plain_number(p, n)) { snprintf(why, room, "This number has more digits than %s.", t->type); return why; }
                if (t->kind == KIND_EXACT && plain_number(p, n)) { put(l, at, AS_NUMBER, p, n); return NULL; }
                return "This is not a number.";
            }
            size_t k = read_number(p, n, s->comma, true, small);
            if (!k && t->kind != KIND_WHOLE) {
                static const char *const words[] = { "nan", "inf", "+inf", "-inf", "infinity", "+infinity", "-infinity" };
                for (int i = 0; i < 7; i++) if (strlen(words[i]) == n && !strncasecmp(words[i], p, n)) {
                    if (l->engine == 'm' || l->engine == 't' || ((l->engine == 'c' || l->engine == 'r') && t->kind == KIND_EXACT) || (l->engine == 's' && (i == 0 || l->s->engine->lasting))) return "This database cannot keep a number like this.";
                    if (l->engine == 's') { put(l, at, AS_NUMBER, words[i][0] == '-' ? "-9e999" : "9e999", words[i][0] == '-' ? 6 : 5); return NULL; }
                    const char *as = i == 0 ? l->engine == 'c' ? "nan" : "NaN" : words[i][0] == '-' ? l->engine == 'c' ? "-inf" : "-Infinity" : l->engine == 'c' ? "inf" : "Infinity";
                    put(l, at, AS_NUMBER, as, strlen(as));
                    return NULL;
                }
            }
            if (!k) {
                int yes = read_truth(p, n, false);
                if (yes >= 0 && t->kind == KIND_WHOLE) { put(l, at, AS_NUMBER, yes ? "1" : "0", 1); return NULL; }
                return "This is not a number.";
            }
            if (t->kind == KIND_REAL) { put(l, at, AS_NUMBER, small, k); return NULL; }
            const char *power = memchr(small, 'e', k) ? memchr(small, 'e', k) : memchr(small, 'E', k);
            if (power && l->engine == 't' && t->kind == KIND_EXACT) {
                if (!(k = in_digits(small, k, sizeof small))) { snprintf(why, room, "This number does not fit %s.", t->type); return why; }
            } else if (power) {
                // A power of ten is written out, as far as the digits are exact.
                small[k] = 0;
                double v = strtod(small, NULL);
                if (fabs(v) >= 1e15) { if (t->kind == KIND_WHOLE) return "This number is too large, or has lost digits."; put(l, at, AS_NUMBER, small, k); return NULL; }
                k = (size_t)snprintf(small, sizeof small, "%.*f", 20, v);
                if (memchr(small, '.', k)) { while (small[k - 1] == '0') k--; if (small[k - 1] == '.') k--; }
            }
            char *point = memchr(small, '.', k);
            if (point && (t->kind == KIND_WHOLE || (t->digits && small + k - point - 1 > t->scale))) {
                // Zeros at the end say nothing.
                while (small[k - 1] == '0') k--;
                if (small[k - 1] == '.') { k--; point = NULL; }
            }
            bool minus = *small == '-';
            if (t->kind == KIND_WHOLE) {
                if (point) return "This column only keeps whole numbers.";
                unsigned __int128 v = 0;
                for (size_t i = minus; i < k; i++) { if (v >> 100) return "This number is too large for the column."; v = v * 10 + (unsigned)(small[i] - '0'); }
                if (minus && !t->below && v) return "This column keeps no numbers below zero.";
                unsigned __int128 most = (unsigned __int128)1 << (t->below ? t->bits - 1 : t->bits);
                if (v > (minus ? most : most - 1)) { snprintf(why, room, "This number is too %s for %s.", minus ? "small" : "large", l->engine == 'c' ? "the column" : t->type); return why; }
            } else if (t->digits) {
                int before = (int)(point ? point - small : (ptrdiff_t)k) - minus, after = point ? (int)(small + k - point) - 1 : 0;
                if (before == 1 && small[minus] == '0') before = 0;
                if (before > t->digits - t->scale) { snprintf(why, room, "This number is too large for %s.", l->engine == 'c' ? "the column" : t->type); return why; }
                if (after > t->scale) { snprintf(why, room, "The column keeps %d of the %d digits after the point.", t->scale, after); return why; }
            }
            // SQLite has no exact numbers with a point, only ones that are the same up to some digit.
            if (l->engine == 's' && t->kind == KIND_EXACT && (point || k - minus > 18)) {
                char back[400];
                small[k] = 0;
                snprintf(back, sizeof back, "%.*f", point ? (int)(small + k - point) - 1 : 0, strtod(small, NULL));
                if (strcmp(back, small)) return "SQLite would round this. A text column does not.";
            }
            put(l, at, AS_NUMBER, small, k);
            return NULL;
        }
        case KIND_BOOL: {
            int yes = read_truth(p, n, true);
            if (yes < 0) return "This is neither true nor false.";
            const char *as = l->engine == 'p' || l->engine == 'c' ? yes ? "true" : "false" : yes ? "1" : "0";
            put(l, at, AS_NUMBER, as, strlen(as));
            return NULL;
        }
        case KIND_DATE: case KIND_STAMP: case KIND_MOMENT: {
            int kind;
            char day[48], utc[48];
            if (!read_when(p, n, t->order, &kind, day)) {
                // Another order that fits only one way is meant that way.
                if (t->order != ORDER_YEAR && read_when(p, n, ORDER_YEAR, &kind, day)) goto known;
                if (far_day(p, n, &kind)) {
                    if (l->engine != 'p' && l->engine != 's' && l->engine != 'd') return "This database cannot keep a date like this.";
                    if (t->kind == KIND_DATE && kind != KIND_DATE) return "This has a time of day, and the column only keeps the date.";
                    put(l, at, AS_TEXT, p, n);
                    return NULL;
                }
                if (n == 10 && !memcmp(p, "0000-00-00", 10)) return "This day does not exist.";
                return t->kind == KIND_DATE ? "This is not a date." : "This is not a date and time.";
            }
        known:;
            size_t k = strlen(day);
            if (t->kind == KIND_DATE) {
                // The time may only be left out when it says nothing.
                if (k > 10) for (size_t i = 10; i < k && day[i] != '+' && day[i] != '-'; i++) if (day[i] >= '1' && day[i] <= '9') return "This has a time of day, and the column only keeps the date.";
                k = 10;
            } else if (kind == KIND_MOMENT && (t->kind == KIND_STAMP || l->engine == 's') && !(l->engine == 'm' && !strncasecmp(t->type, "timestamp", 9)) && l->engine != 'c') {
                k = to_utc(day, utc);
                if (!k) return "This is not a date and time.";
                memcpy(day, utc, k + 1);
                if (l->engine == 's' && t->kind == KIND_MOMENT) { memcpy(day + k, "+00:00", 7); k += 6; }
            }
            if (l->engine == 't' && !memcmp(day, "0000", 4)) return "This day does not exist.";
            // Every login of SQL Server understands this form, whatever its language.
            if (l->engine == 't' && t->kind != KIND_DATE) {
                if (k == 10) { memcpy(day + k, "T00:00:00", 9); k += 9; }
                else if (day[10] == ' ') day[10] = 'T';
            }
            put(l, at, AS_TEXT, day, k);
            return NULL;
        }
        case KIND_JSON:
            if (json && c->raw) { put(l, at, AS_TEXT, p, n); return NULL; }
            // A column of text in another database that holds JSON is read the way a CSV is.
            if (is_json(p, n) && (!json || (t->order != TEXT_IS_TEXT && (*p == '{' || *p == '[' || is_cross(s->path))))) { put(l, at, AS_TEXT, p, n); return NULL; }
            if (!json) return "This is not JSON.";
            l->space.len = 0;
            json_text(&l->space, c->data, c->len);
            put(l, at, AS_TEXT, l->space.data, l->space.len);
            return NULL;
        case KIND_NESTED:
            if (l->engine == 'm') {
                l->space.len = 0;
                if (!vector_hex(&l->space, p, n)) return "A vector is a list of numbers, such as [0.1, 0.2].";
                // ClickHouse has no list that is missing, only one with nothing in it, and a vector always has something.
                if (l->space.len == 3 && !t->required) put(l, at, AS_NULL, NULL, 0); else put(l, at, AS_NUMBER, l->space.data, l->space.len);
                return NULL;
            }
            if ((*p == '[' || (*p == '{' && l->engine == 'c')) && is_json(p, n)) {
                l->space.len = 0;
                list_out(&l->space, p, p + n, l->engine == 'c', (Part){ t->type, strlen(t->type) }, 0);
                put(l, at, AS_LIST, l->space.data, l->space.len);
            } else put(l, at, AS_LIST, p, n);
            return NULL;
        case KIND_BYTES: {
            // The ways in which databases write bytes. Anything else is taken as it stands.
            size_t from = n >= 2 && (!memcmp(p, "\\x", 2) || !memcmp(p, "0x", 2)) ? 2 : 0, end = n;
            if (n >= 3 && (*p | 32) == 'x' && p[1] == '\'' && p[n - 1] == '\'') { from = 2; end = n - 1; }
            bool is = from && (end - from) % 2 == 0;
            for (size_t i = from; is && i < end; i++) is = nibble(p[i]) >= 0;
            if (is) {
                l->space.len = 0;
                buf_room(&l->space, n + 1);
                for (size_t i = from; i < end; i += 2) l->space.data[l->space.len++] = (char)(nibble(p[i]) << 4 | nibble(p[i + 1]));
                p = l->space.data;
                n = l->space.len;
            }
            if (t->length && n > t->length) { snprintf(why, room, "This has %zu bytes, and the column keeps %llu.", n, (unsigned long long)t->length); return why; }
            if (l->engine == 't' && !sqlserver_fits(t, p, n)) return "This is too long for the column.";
            put(l, at, AS_BYTES, p, n);
            return NULL;
        }
        case KIND_BITS:
            for (size_t i = 0; i < n; i++) if (p[i] != '0' && p[i] != '1') return "This column only keeps the digits 0 and 1.";
            if (l->engine != 'm') { put(l, at, AS_TEXT, p, n); return NULL; }
            if (n > 64) return "This number is too large for the column.";
            snprintf(small, sizeof small, "b'%.*s'", (int)n, p);
            put(l, at, AS_NUMBER, small, n + 3);
            return NULL;
        default: break;
    }
    if (!strcasecmp(t->type, "uuid") || !strcasecmp(t->type, "Nullable(UUID)")) {
        while (n && *p == ' ') { p++; n--; }
        while (n && p[n - 1] == ' ') n--;
        if (n == 38 && *p == '{') { p++; n -= 2; }
        if (!n && !t->required) { put(l, at, AS_NULL, NULL, 0); return NULL; }
        if (n == 32) {
            bool is = true;
            for (size_t i = 0; i < 32; i++) is &= nibble(p[i]) >= 0;
            if (is) { snprintf(small, sizeof small, "%.8s-%.4s-%.4s-%.4s-%.12s", p, p + 8, p + 12, p + 16, p + 20); p = small; n = 36; }
        }
        if (!is_uuid(p, n)) return "This is not a UUID.";
    }
    // JSON that is only a text keeps its quotes in a column of text, or it would not be JSON any more.
    if (text && json && !c->raw && t->order == TEXT_IS_TEXT && is_cross(s->path)) {
        l->space.len = 0;
        json_text(&l->space, p, n);
        p = l->space.data;
        n = l->space.len;
    }
    if (!good_letters((const uint8_t *)p, n)) {
        if (l->engine != 'c') return "These bytes are not text in UTF-8.";
    }
    if (l->engine == 't' && memchr(p, 0, n)) return "Use a binary column for a zero byte.";
    if (l->engine == 'p' && memchr(p, 0, n)) return "PostgreSQL keeps no zero byte in a text.";
    if (t->length) {
        uint64_t k = t->in_bytes ? n : letters_in(p, n);
        if (k > t->length && !t->in_bytes) { size_t e = n; while (e && p[e - 1] == ' ' && k > t->length) { e--; k--; } }
        if (k > t->length) {
            if (widens(l, t)) { l->narrow = true; return "narrow"; }
            snprintf(why, room, "This has %llu %s, and the column keeps %llu.", (unsigned long long)k, t->in_bytes ? "bytes" : "letters", (unsigned long long)t->length);
            return why;
        }
    }
    if (l->engine == 't' && !sqlserver_fits(t, p, n)) {
        if (widens(l, t)) { l->narrow = true; return "narrow"; }
        return "This is too long for the column.";
    }
    put(l, at, AS_TEXT, p, n);
    return NULL;
}

// ---- sending

// Where rows cannot be taken back, the first one that the server refuses ends it.
static bool lasting(const Load *l) { return l->s->engine->lasting && !*l->undo && (!l->way->waits || l->direct); }
static bool too_many(const Load *l) { return !l->skip && (l->bad_rows >= MOST_BAD_STOPPING || (l->refused && lasting(l))); }

// Whether a server refused a row because its key is there already. Each has a code of its own for that.
static bool is_clash(const Result *r) {
    static const char *const codes[] = { "23505", "1062", "1586", "2627", "2601", "1555", "2067" };
    for (size_t i = 0; r->code && i < sizeof codes / sizeof *codes; i++) if (!strcmp(r->code, codes[i])) return true;
    return false;
}

// Sends what is held. False when nothing more should follow, with the reason in the answer.
static bool flush(Load *l) {
    Session *s = l->s;
    uint32_t at = l->sent;
    if (!l->window) l->window = l->way->rows;
    while (at < l->held) {
        if (l->gone[at]) { at++; if (l->suspect) l->suspect--; if (l->sure) l->sure--; continue; }
        if (s->cancelled) { result_fail(l->r, BQL_CANCELLED, "Stopped."); return false; }
        // Half of the rows that hold a bad one, until it stands alone.
        uint32_t end = at, most = l->sure ? l->sure : l->alone || l->suspect == 1 ? 1 : l->suspect ? l->suspect / 2 : l->window;
        if (!l->sure) l->alone = false;
        while (end < l->held && end - at < most && !l->gone[end]) end++;
        l->from = at;
        l->many = end - at;
        l->done = 0;
        l->fault = l->guess = -1;
        l->fatal = false;
        l->fault_value = NULL;
        if (l->way->send(s, l, l->r)) {
            // It may have taken fewer than it was offered.
            l->in += l->many;
            at += l->many;
            l->since += l->many;
            bool sought = l->suspect || l->sure;
            l->suspect -= l->many < l->suspect ? l->many : l->suspect;
            l->sure -= l->many < l->sure ? l->many : l->sure;
            if (!sought) l->window = l->window < l->way->rows / 4 ? l->window * 4 : l->way->rows;
            s->seen_rows = l->in;
            continue;
        }
        Result *r = l->r;
        l->in += l->done;
        at += l->done;
        l->many -= l->done;
        l->since += l->done;
        if (l->fatal || s->cancelled || r->status != BQL_ERROR) return false;
        if (l->fault < 0 && l->many > 1) {
            // Somewhere in here is a row that does not fit.
            l->suspect = l->many;
            l->alone = l->guess >= 0 && l->guess < l->many;
            l->sure = l->alone ? (uint32_t)l->guess : 0;
            result_forget(r);
            continue;
        }
        uint32_t which = at + (l->fault < 0 ? 0 : (uint32_t)l->fault);
        if (which >= l->held) which = at;
        const char *column = NULL;
        if (r->hint && !strncmp(r->hint, "column ", 7)) for (uint32_t i = 0; i < l->count; i++) if (!strcmp(l->targets[i].plain, r->hint + 7)) column = l->targets[i].plain;
        // The rows before it are good and were taken back with it, so they go alone, and only once more.
        l->sure = which - at;
        l->suspect = 0;
        l->alone = false;
        // Rows like this tend to come at the same distance, so the next block is about that long.
        l->since += which - at;
        l->window = l->since < 16 ? 16 : l->since < l->way->rows ? l->since : l->way->rows;
        l->since = 0;
        bad_row(l, l->lines[which], l->tells >= 0 ? text_of(l->keys.data + l->key_at[which], l->key_at[which + 1] - l->key_at[which]) : NULL, column, l->fault_value, l->fault_value ? strlen(l->fault_value) : 0, r->error ? r->error : "The server did not take this row.");
        l->clash |= is_clash(r);
        result_forget(r);
        l->gone[which] = 1;
        l->refused = true;
        l->bad_rows++;
        if (too_many(l)) break;
    }
    l->held = l->sent = 0;
    l->batch++;
    l->rows.len = l->keys.len = 0;
    return !too_many(l);
}

static bool take(Source *src, void *arg) {
    Load *l = arg;
    Session *s = l->s;
    if (s->cancelled) { result_fail(l->r, BQL_CANCELLED, "Stopped."); return false; }
    char why[200];
    bool bad = false;
    size_t from = l->rows.len;
    bool plain = src->form == FORM_CSV || src->form == FORM_TSV;
    if (src->odd || (plain && src->count != src->columns)) {
        if (!src->odd) snprintf(why, sizeof why, "This line has %u %s instead of %u.", src->count, src->count == 1 ? "value" : "values", src->columns);
        bad_row(l, src->line, key_here(l), NULL, src->count ? src->cells[0].data : "", src->count ? src->cells[0].len : 0, src->odd ? src->odd : why);
        bad = true;
    } else for (uint32_t i = 0; i < l->count; i++) {
        const Target *t = &l->targets[i];
        const Cell *c = t->from < src->count ? &src->cells[t->from] : NULL;
        const char *no = fit(l, i, t, c, why, sizeof why);
        if (l->narrow) return false;
        if (no) { bad_row(l, src->line, key_here(l), t->plain, c && !c->null ? c->data : NULL, c ? c->len : 0, no); bad = true; }
    }
    if (!bad && l->largest && l->rows.len - from > l->largest) { bad_row(l, src->line, key_here(l), NULL, NULL, 0, "This row is larger than the server takes at once."); bad = true; }
    if (bad || l->trying) {
        l->rows.len = from;
        l->bad_rows += bad;
        return !too_many(l);
    }
    if (l->held + 1 >= l->room) {
        l->room = l->room ? l->room * 2 : 4096;
        l->starts = realloc(l->starts, (l->room + 1) * sizeof *l->starts);
        l->lines = realloc(l->lines, l->room * sizeof *l->lines);
        l->gone = realloc(l->gone, l->room);
        if (l->tells >= 0) l->key_at = realloc(l->key_at, (l->room + 1) * sizeof *l->key_at);
        if (!l->starts || !l->lines || !l->gone || (l->tells >= 0 && !l->key_at)) abort();
    }
    l->starts[l->held] = from;
    l->lines[l->held] = src->line;
    if (l->tells >= 0) {
        const Cell *key = key_cell(l);
        l->key_at[l->held] = l->keys.len;
        if (key) buf_add(&l->keys, key->data, key->len);
        l->key_at[l->held + 1] = l->keys.len;
    }
    l->gone[l->held++] = 0;
    l->starts[l->held] = l->rows.len;
    // After a row that did not fit they go in small parts until all is well again.
    if (l->way->ahead && (!l->window || l->window >= l->way->rows) && !l->way->ahead(s, l, l->r)) return false;
    return (l->rows.len < l->way->bytes && l->held < l->way->rows) || flush(l);
}

void load_names(const Load *l, Buf *out, const char *begin) {
    buf_say(out, begin);
    buf_say(out, l->table);
    buf_say(out, " (");
    for (uint32_t i = 0; i < l->count; i++) { if (i) buf_say(out, ", "); buf_say(out, l->targets[i].name); }
    buf_say(out, ")");
}

uint32_t load_each(const Load *l, Buf *out, int which, const char *between, const char *pattern) {
    uint32_t n = 0;
    for (uint32_t i = 0; i < l->count; i++) {
        const Target *t = &l->targets[i];
        if (which != EVERY && t->key != (which == KEYS)) continue;
        if (n++) buf_say(out, between);
        for (const char *p = pattern; *p; p++) {
            char number[16];
            snprintf(number, sizeof number, "%u", i + 1);
            if (*p == '@') buf_say(out, t->name); else if (*p == '#') buf_say(out, number); else buf_add(out, p, 1);
        }
    }
    return n;
}

void load_waiting(const Load *l, Buf *out) {
    if (l->waiting) { buf_say(out, l->waiting); return; }
    if (l->engine == 'p') buf_say(out, "pg_temp.");
    if (l->engine == 's') buf_say(out, "temp.");
    if (l->engine == 't') buf_say(out, "#");
    if (l->engine == 'm') {
        // Beside the table, since a connection may have no database of its own.
        const char *dot = NULL;
        bool quoted = false;
        for (const char *p = l->table; *p; p++) if (*p == '`') quoted = !quoted; else if (*p == '.' && !quoted) dot = p;
        if (dot) buf_add(out, l->table, (size_t)(dot + 1 - l->table));
    }
    buf_say(out, "bloodql_rows");
}

void load_make_waiting(const Load *l, Buf *out) {
    buf_say(out, "CREATE TEMPORARY TABLE ");
    load_waiting(l, out);
    // One of a kind there, so that a repeated key meets the row before it.
    if (l->engine == 'm' && l->there != THERE_COUNT) { buf_say(out, " (UNIQUE KEY bloodql_key ("); load_each(l, out, KEYS, ", ", "@"); buf_say(out, "))"); }
    buf_say(out, l->engine == 'p' ? " ON COMMIT DROP AS SELECT " : " AS SELECT ");
    load_each(l, out, EVERY, ", ", "@");
    buf_say(out, " FROM ");
    buf_say(out, l->table);
    // Not one row of it, only what kind of values the columns take.
    buf_say(out, " WHERE 1 = 0");
}

// One number, asked for in the middle of everything.
static bool ask_number(Load *l, const char *sql, uint64_t *out) {
    Statement st = { .sql = sql, .expected = -1 };
    Request q = { .statements = 1, .max_rows = 1, .list = &st };
    Result *said = result_new();
    bool ok = l->way->statement(l->s, &q, &st, said) && said->status == BQL_OK && result_number(said, out);
    if (!ok) result_fail(l->r, said->status == BQL_OK ? BQL_ERROR : said->status, said->error ? said->error : "The rows could not be counted.");
    result_drop(said);
    return ok;
}

// How many rows wait, how many keys they have, and how many of those the table has already. A key without a value is
// never the same as another one.
static bool ask_waiting(Load *l) {
    uint64_t keys = 0, empty = 0;
    static const char *const heads[] = { "SELECT COUNT(*) FROM ", "SELECT COUNT(*) FROM (SELECT DISTINCT ", "SELECT COUNT(*) FROM ", "SELECT COUNT(*) FROM (SELECT DISTINCT " };
    uint64_t *const to[] = { &l->count_of.rows, &keys, &empty, &l->count_of.there };
    Buf sql = { 0 };
    bool ok = true;
    for (int i = 0; ok && i < 4; i++) {
        sql.len = 0;
        buf_say(&sql, heads[i]);
        if (i == 1 || i == 3) { load_each(l, &sql, KEYS, ", ", "@"); buf_say(&sql, " FROM "); }
        load_waiting(l, &sql);
        if (i == 1) { buf_say(&sql, " WHERE "); load_each(l, &sql, KEYS, " AND ", "@ IS NOT NULL"); buf_say(&sql, ") bloodql_a"); }
        if (i == 2) { buf_say(&sql, " WHERE "); load_each(l, &sql, KEYS, " OR ", "@ IS NULL"); }
        if (i == 3) { buf_say(&sql, ") bloodql_a JOIN "); buf_say(&sql, l->table); buf_say(&sql, " bloodql_b ON "); load_each(l, &sql, KEYS, " AND ", "bloodql_b.@ = bloodql_a.@"); }
        buf_add(&sql, "", 1);
        ok = ask_number(l, sql.data, to[i]);
    }
    free(sql.data);
    l->count_of.keys = keys + empty;
    return ok;
}

static bool count_waiting(Load *l) {
    // Where no table can wait, they were counted on the way.
    if (!l->way->counts && !ask_waiting(l)) return false;
    Result *r = l->r;
    const char *const names[] = { "rows", "new", "there" };
    const uint64_t values[] = { l->count_of.rows, l->count_of.keys - l->count_of.there, l->count_of.there };
    result_columns(r, 3);
    for (int i = 0; i < 3; i++) {
        char text[24];
        r->names[i] = copy_text(names[i]);
        r->types[i] = copy_text("bigint");
        result_value(r, text, (size_t)snprintf(text, sizeof text, "%llu", (unsigned long long)values[i]), false);
    }
    return true;
}

static void understand_type(Load *l, Target *t) {
    const char *type = t->type;
    t->kind = kind_in(type, l->engine);
    if (!strncasecmp(type, "timestamp", 9) && strcasestr(type, "with time zone")) t->kind = KIND_MOMENT;
    if (!strncasecmp(type, "bit", 3) && l->engine != 's' && l->engine != 't' && !strstr(type, "[]")) t->kind = KIND_BITS;
    // A day in ClickHouse is a moment, and it says so by its zone.
    const char *open = strchr(type, '(');
    while (open && (!strncasecmp(open + 1, "Nullable(", 9) || !strncasecmp(type, "Nullable(", 9) || !strncasecmp(type, "LowCardinality(", 15))) { type = open + 1; open = strchr(type, '('); }
    uint64_t a = open ? strtoull(open + 1, NULL, 10) : 0;
    const char *comma = open ? strchr(open, ',') : NULL;
    if (l->engine != 's') {
        // DuckDB takes a length and then keeps any text.
        if (t->kind == KIND_TEXT && open && l->engine != 'd') {
            if (!strncasecmp(type, "varchar", 7) || !strncasecmp(type, "char", 4) || !strncasecmp(type, "nvarchar", 8) || !strncasecmp(type, "nchar", 5)) t->length = a;
            if (!strncasecmp(type, "FixedString", 11)) { t->length = a; t->in_bytes = true; }
        }
        if (t->kind == KIND_BYTES && open) t->length = a;
        if (t->kind == KIND_EXACT) {
            if (!strncasecmp(type, "decimal", 7) || !strncasecmp(type, "numeric", 7)) {
                t->digits = (int)a;
                t->scale = comma ? atoi(comma + 1) : 0;
                // `Decimal64(3)` of ClickHouse only says the second number.
                int bits = l->engine == 'c' && isdigit((unsigned char)type[7]) ? atoi(type + 7) : 0;
                if (bits) { t->digits = bits == 32 ? 9 : bits == 64 ? 18 : bits == 128 ? 38 : 76; t->scale = (int)a; }
                if (!t->digits && l->engine == 'm') t->digits = 10;
                if (!open && l->engine == 'd') { t->digits = 18; t->scale = 3; }
            } else if (l->engine == 't') { t->digits = !strncasecmp(type, "small", 5) ? 10 : 19; t->scale = 4; }
            else { t->digits = 80; t->scale = 0; }
        }
    }
    t->bits = 64;
    t->below = true;
    if (t->kind != KIND_WHOLE || l->engine == 's') return;
    if (l->engine == 'c') { t->below = strncasecmp(type, "U", 1) != 0; t->bits = atoi(type + (t->below ? 3 : 4)); if (t->bits < 8 || t->bits > 64) t->bits = 64; return; }
    if (l->engine == 'd' && (*type | 32) == 'u') { t->below = false; type++; }
    t->bits = !strncasecmp(type, "tinyint", 7) ? 8 : !strncasecmp(type, "small", 5) || !strcasecmp(type, "int2") ? 16 : !strncasecmp(type, "mediumint", 9) ? 24 : !strncasecmp(type, "big", 3) || !strcasecmp(type, "int8") ? 64 : 32;
    if (strcasestr(type, "unsigned") || (l->engine == 't' && t->bits == 8)) t->below = false;
}

static void understand(Load *l, Target *t) {
    understand_type(l, t);
    if (l->engine == 't') t->form = sqlserver_form(t);
}

// The first statement makes the table and the second one takes it away again. The third is the table with four
// values for every column, which are the number of the value in the file, the name in SQL, the plain name, the type,
// the order of dates, and whether it needs a value. The fourth is the file with how it is written. The second one may
// have values as well, which are what happens to rows that are there already and the columns that tell, counted from zero.
enum { EACH = 6, PLACE_VALUES = 7 };

static uint32_t number(const char *v) { return v ? (uint32_t)strtoul(v, NULL, 10) : 0; }

Source *source_from(const Statement *st) {
    Source *s = calloc(1, sizeof *s);
    if (!s) abort();
    s->path = copy_text(st->sql);
    s->form = number(st->values[0]);
    s->apart = (char)number(st->values[1]);
    s->bare = number(st->values[2]) == 1;
    s->exact = number(st->values[2]) == 2;
    s->comma = number(st->values[3]) == 1;
    s->code = (int)number(st->values[4]);
    s->sheet = copy_text(st->values[5]);
    return s;
}

static void tell_bad(Load *l, Result *r) {
    // A sheet, a Parquet file and another table have rows and no lines. A table gives them in any order, so its key says more.
    const char *const names[] = { l->tells >= 0 ? l->src->names[l->tells] : is_cross(l->src->path) || l->src->form == FORM_EXCEL || l->src->form == FORM_PARQUET ? "Row" : "Line", "Column", "Value", "Problem" };
    static const char *const types[] = { "bigint", "text", "text", "text" };
    result_columns(r, 4);
    for (int i = 0; i < 4; i++) { r->names[i] = copy_text(names[i]); r->types[i] = copy_text(types[i]); }
    if (l->bads) qsort(l->bad, l->bads, sizeof *l->bad, by_line);
    for (uint64_t i = 0; i < l->bads; i++) {
        const Bad *b = &l->bad[i];
        char line[24];
        if (b->key) result_value(r, b->key, strlen(b->key), false);
        else result_value(r, line, (size_t)snprintf(line, sizeof line, "%llu", (unsigned long long)b->line), l->tells >= 0);
        result_value(r, b->column ? b->column : "", b->column ? strlen(b->column) : 0, !b->column);
        result_value(r, b->value ? b->value : "", b->value ? strlen(b->value) : 0, !b->value);
        result_value(r, b->problem, strlen(b->problem), false);
    }
}

// The file is read again from the beginning with the names it has, so later names in JSON change nothing.
static bool read_all(Load *l) {
    Source *s = l->src;
    s->row = take;
    s->arg = l;
    return source_read(s);
}

// The table with room for any text, as a request of its own. Its strings are those of `q`, but for what `own` holds.
static void widen_request(const Request *q, Statement *list, const char **values, Buf *own, Request *out) {
    memcpy(list, q->list, 4 * sizeof *list);
    memcpy(values, q->list[2].values, q->list[2].params * sizeof *values);
    buf_say(own, q->list[0].sql);
    buf_add(own, "", 1);
    for (uint32_t i = 0; i + EACH <= q->list[2].params; i += EACH) {
        if (!values[i + 3] || strcasecmp(values[i + 3], SHORT_TEXT) || number(values[i + 5]) == 1) continue;
        // `create table` has each column on a line of its own, as its name and its type.
        Buf line = { 0 };
        buf_say(&line, "\n    "); buf_say(&line, values[i + 1]); buf_say(&line, " "); buf_say(&line, values[i + 3]); buf_add(&line, "", 1);
        char *at = strstr(own->data, line.data);
        // The new one is a letter shorter.
        if (at) { char *end = at + strlen(line.data); memcpy(end - strlen(SHORT_TEXT), LONG_TEXT, strlen(LONG_TEXT)); memmove(end - 1, end, strlen(end) + 1); }
        values[i + 3] = LONG_TEXT;
        free(line.data);
    }
    list[0].sql = own->data;
    list[2].values = values;
    list[2].sizes = NULL;
    *out = *q;
    out->list = list;
}

static bool load_once(Session *s, Request *q, Result *r);

void load_run(Session *s, Request *q, Result *r) {
    if (load_once(s, q, r) || s->cancelled) return;
    // Nothing is in yet, so all of it can begin again. That is rare, since such a text would have to come after 100,000 short ones.
    result_forget(r);
    Statement list[4];
    const char **values = calloc(q->list[2].params, sizeof *values);
    if (!values) abort();
    Buf own = { 0 };
    Request wide;
    widen_request(q, list, values, &own, &wide);
    load_once(s, &wide, r);
    free(own.data);
    free(values);
}

// False when a text was too long for a column that can be made wider, and then nothing is in.
static bool load_once(Session *s, Request *q, Result *r) {
    if (q->statements != 4 || !s->engine->loader || q->list[2].params % EACH || q->list[3].params < PLACE_VALUES) { result_fail(r, BQL_ERROR, "This cannot be imported here."); return true; }
    // A question first, since it also brings back a connection that went away.
    Statement hello = { .sql = "SELECT 1", .expected = -1 };
    Request ask = { .flags = BQL_READ_ONLY, .statements = 1, .max_rows = 1, .list = &hello };
    Result *said = result_new();
    s->engine->run(s, &ask, said);
    bool ok = said->status == BQL_OK;
    if (!ok) { result_fail(r, said->status, said->error); r->code = copy_text(said->code); }
    result_drop(said);
    if (!ok) return true;
    // A stop right behind a good answer closes the line of a service.
    if (!s->conn) { result_fail(r, BQL_CANCELLED, "Stopped."); return true; }

    Load *l = calloc(1, sizeof *l);
    if (!l) abort();
    l->way = s->engine->loader;
    l->engine = l->way->as ? l->way->as : s->engine->speaks;
    l->s = s; l->q = q; l->r = r;
    l->before = q->list[0].sql;
    l->undo = q->list[1].sql;
    l->table = q->list[2].sql;
    l->count = q->list[2].params / EACH;
    l->targets = calloc(l->count + 1, sizeof *l->targets);
    if (!l->targets) abort();
    for (uint32_t i = 0; i < l->count; i++) {
        const char **v = q->list[2].values + i * EACH;
        Target *t = &l->targets[i];
        *t = (Target){ .from = v[0] ? number(v[0]) : UINT32_MAX, .name = v[1] ? v[1] : "", .plain = v[2] ? v[2] : "", .type = v[3] ? v[3] : "", .order = (int)number(v[4]), .required = number(v[5]) == 1 };
        understand(l, t);
    }
    const Statement *same = &q->list[1];
    l->there = same->params ? (int)number(same->values[0]) : THERE_STOP;
    uint32_t keys = 0;
    for (uint32_t i = 1; i < same->params; i++) { uint32_t at = number(same->values[i]); if (at < l->count) { l->targets[at].key = true; keys++; } }
    if (l->there != THERE_STOP && (!keys || l->there > THERE_COUNT || l->engine == 'c')) { result_fail(r, BQL_ERROR, "Rows that are there already cannot be told apart here."); free(l->targets); free(l); return true; }
    l->src = source_from(&q->list[3]);
    // What does not fit is not counted, and the import says it later.
    l->skip = l->there == THERE_COUNT || number(q->list[3].values[6]) == 1;
    l->src->seen = &s->seen_bytes;
    if (is_cross(l->src->path)) l->src->ends = &s->cancelled;
    s->seen_rows = 0;
    s->seen_bytes = 0;
    // JSON has its columns named one after another as they were found while looking.
    if (l->src->form == FORM_JSON || l->src->form == FORM_LINES) {
        uint32_t names = q->list[3].params - PLACE_VALUES;
        source_columns(l->src, names);
        for (uint32_t i = 0; i < names; i++) l->src->names[i] = copy_text(q->list[3].values[PLACE_VALUES + i]);
    }
    // A copy has no sheet, and says there which of its values is the key.
    l->tells = is_cross(l->src->path) && l->src->sheet && *l->src->sheet && number(l->src->sheet) < l->src->columns ? (int64_t)number(l->src->sheet) : -1;
    // Earlier batches cannot be taken back, so every value is tried before the first one goes in.
    bool fine = !l->way->know || l->way->know(s, l, r);
    if (fine && ((!l->skip && lasting(l)) || l->ahead)) {
        l->trying = true;
        fine = read_all(l) && (l->skip || !l->bad_rows) && !s->cancelled;
        l->trying = false;
        // The rows that stay out are found and told once more.
        if (l->skip) {
            for (uint64_t i = 0; i < l->bads; i++) { free(l->bad[i].value); free(l->bad[i].problem); free(l->bad[i].key); }
            l->bads = l->bad_rows = 0;
        }
    }
    if (fine && l->way->begin(s, l, r)) {
        bool read = read_all(l);
        l->last = true;
        bool whole = read && !l->narrow && !too_many(l) && r->status == BQL_OK && flush(l) && r->status == BQL_OK && !s->cancelled;
        bool keep = whole && (l->skip || !l->bad_rows);
        if (l->there == THERE_COUNT) { fine = keep && count_waiting(l); keep = false; }
        if (!l->way->end(s, l, r, keep)) keep = false;
        if (keep) r->affected = l->in;
        if (l->there != THERE_COUNT) fine = keep;
    } else fine = false;
    if (l->way->over) l->way->over(l);
    if (l->src->problem) {
        char why[600];
        snprintf(why, sizeof why, l->src->line > 1 && !is_cross(l->src->path) ? "Line %llu. %s" : "%.0llu%s", l->src->line > 1 && !is_cross(l->src->path) ? (unsigned long long)l->src->line : 0ull, l->src->problem);
        result_fail(r, BQL_ERROR, why);
        fine = false;
    }
    if (s->cancelled && !fine && (!r->code || strcmp(r->code, "undo"))) result_fail(r, BQL_CANCELLED, "Stopped.");
    if (!fine && !l->narrow && r->status == BQL_OK && l->bad_rows) {
        char why[200];
        if (l->in && lasting(l)) snprintf(why, sizeof why, "The server refused a row, and %llu rows before it are in already. %s cannot take them back.", (unsigned long long)l->in, s->engine->title);
        else if (l->bad_rows >= MOST_BAD_STOPPING) snprintf(why, sizeof why, "At least 1,000 rows do not fit, so nothing was %s.", is_cross(l->src->path) ? "copied" : "imported");
        else snprintf(why, sizeof why, "%llu %s not fit, so nothing was %s.", (unsigned long long)l->bad_rows, l->bad_rows == 1 ? "row does" : "rows do", is_cross(l->src->path) ? "copied" : "imported");
        result_fail(r, BQL_ERROR, why);
        free(r->code);
        // Rows that do not fit are one thing, and a table that has them already is another.
        r->code = copy_text(l->clash && !*l->before ? "there" : "rows");
    }
    if (!fine) r->affected = 0;
    // Without a way back, what is in stays in, and that has to be said.
    if (!fine && l->in && lasting(l)) r->affected = l->in;
    r->written = l->bad_rows;
    if (l->bads && l->there != THERE_COUNT && !l->narrow) tell_bad(l, r);
    free(r->command);
    char what[40] = "IMPORT";
    if (l->there != THERE_STOP) snprintf(what, sizeof what, "IMPORT %llu", (unsigned long long)l->fresh);
    r->command = copy_text(what);
    for (uint64_t i = 0; i < l->bads; i++) { free(l->bad[i].value); free(l->bad[i].problem); free(l->bad[i].key); }
    free(l->bad);
    free(l->rows.data); free(l->space.data); free(l->other.data);
    free(l->starts); free(l->lines); free(l->gone);
    free(l->keys.data); free(l->key_at);
    free(l->targets);
    source_free(l->src);
    // A server that could not take back what was in has said so, and that stands.
    bool again = l->narrow && !fine && r->status == BQL_OK;
    free(l);
    return !again;
}
