#include "trino.h"
#include "cross.h"
#include "read.h"
#include "vector.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <openssl/evp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

enum { PIECE = 1 << 20 };

bool flow_fail(Flow *f, const char *why) {
    if (!f->problem) f->problem = copy_text(why);
    return false;
}

bool flow_push(Flow *f) {
    if (f->shown) return true;
    size_t at = 0;
    while (at < f->out.len) {
        ssize_t n = write(f->fd, f->out.data + at, f->out.len - at);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) {
            char why[200];
            snprintf(why, sizeof why, errno == ENOSPC ? "The disk is full." : "The file could not be written. %s.", strerror(errno));
            return flow_fail(f, why);
        }
        at += (size_t)n;
    }
    f->written += f->out.len;
    f->out.len = 0;
    if (f->seen_bytes) atomic_store(f->seen_bytes, f->written);
    if (f->seen_rows) atomic_store(f->seen_rows, f->rows);
    return true;
}

// ---- what a column holds

static bool begins(const char *text, const char *with) { return strncasecmp(text, with, strlen(with)) == 0; }

int kind_of(const char *type) {
    for (bool again = true; again;) {
        again = false;
        if (begins(type, "nullable(")) { type += 9; again = true; }
        if (begins(type, "lowcardinality(")) { type += 15; again = true; }
    }
    if (strstr(type, "[]") || begins(type, "array(") || begins(type, "map(") || begins(type, "tuple(") || begins(type, "nested(")) return KIND_NESTED;
    // A long type of ClickHouse comes without what is in it.
    static const char *const bare[] = { "Array", "Map", "Tuple", "Nested" };
    for (size_t i = 0; i < sizeof bare / sizeof *bare; i++) if (strcmp(type, bare[i]) == 0) return KIND_NESTED;
    if (strcasestr(type, "range") || begins(type, "interval") || begins(type, "point")) return KIND_TEXT;
    if (begins(type, "bool")) return KIND_BOOL;
    if (strcmp(type, "bit") == 0) return KIND_BITS;
    if (begins(type, "json")) return KIND_JSON;
    if (begins(type, "bytea") || begins(type, "blob") || begins(type, "tinyblob") || begins(type, "mediumblob") || begins(type, "longblob") || begins(type, "varbinary") || begins(type, "binary")) return KIND_BYTES;
    if (begins(type, "timestamptz") || begins(type, "timestamp with time zone")) return KIND_MOMENT;
    if (begins(type, "timestamp") || begins(type, "datetime")) return KIND_STAMP;
    if (begins(type, "date")) return KIND_DATE;
    if (begins(type, "float") || begins(type, "double") || begins(type, "real") || begins(type, "bfloat")) return KIND_REAL;
    if (begins(type, "numeric") || begins(type, "decimal") || begins(type, "int128") || begins(type, "int256") || begins(type, "uint128") || begins(type, "uint256")) return KIND_EXACT;
    static const char *const whole[] = { "int", "uint", "smallint", "bigint", "tinyint", "mediumint", "serial", "bigserial", "smallserial", "year" };
    for (size_t i = 0; i < sizeof whole / sizeof *whole; i++) if (begins(type, whole[i])) return KIND_WHOLE;
    return KIND_TEXT;
}

// Some names mean something else in SQL Server. PostgreSQL writes money with a sign and commas, and its bit is a row of bits.
int kind_in(const char *type, char engine) {
    if (engine == 'r') {
        if (begins(type, "row(")) return KIND_NESTED;
        if (strcasecmp(type, "number") == 0) return KIND_EXACT;
        // The digits of the seconds stand before it, as in `timestamp(6) with time zone`.
        if (begins(type, "timestamp") && strcasestr(type, "with time zone")) return KIND_MOMENT;
    }
    if (engine == 'd') {
        size_t n = strlen(type);
        if ((n && type[n - 1] == ']') || begins(type, "struct(") || begins(type, "union(")) return KIND_NESTED;
        if (begins(type, "hugeint") || begins(type, "uhugeint") || begins(type, "bignum")) return KIND_EXACT;
        if (begins(type, "utinyint") || begins(type, "usmallint") || begins(type, "ubigint")) return KIND_WHOLE;
        if (begins(type, "enum(")) return KIND_TEXT;
    }
    if (engine == 'm' && begins(type, "vector")) return KIND_NESTED;
    if (engine != 't') return kind_of(type);
    if (begins(type, "money") || begins(type, "smallmoney")) return KIND_EXACT;
    if (strcasecmp(type, "bit") == 0) return KIND_BOOL;
    if (strcasecmp(type, "image") == 0 || strcasecmp(type, "timestamp") == 0 || strcasecmp(type, "rowversion") == 0) return KIND_BYTES;
    if (begins(type, "datetimeoffset")) return KIND_MOMENT;
    if (begins(type, "smalldatetime")) return KIND_STAMP;
    return kind_of(type);
}

bool plain_number(const char *p, size_t n) {
    size_t i = 0, from;
    if (i < n && p[i] == '-') i++;
    for (from = i; i < n && isdigit((unsigned char)p[i]); i++) {}
    if (i == from || (i - from > 1 && p[from] == '0')) return false;
    if (i < n && p[i] == '.') {
        for (from = ++i; i < n && isdigit((unsigned char)p[i]); i++) {}
        if (i == from) return false;
    }
    if (i < n && (p[i] == 'e' || p[i] == 'E')) {
        if (++i < n && (p[i] == '+' || p[i] == '-')) i++;
        for (from = i; i < n && isdigit((unsigned char)p[i]); i++) {}
        if (i == from) return false;
    }
    return i == n;
}

static bool digits(const char *p, size_t n, size_t many, int64_t *out) {
    if (n < many) return false;
    *out = 0;
    for (size_t i = 0; i < many; i++) { if (!isdigit((unsigned char)p[i])) return false; *out = *out * 10 + p[i] - '0'; }
    return true;
}

bool read_date(const char *p, size_t n, int64_t *days, size_t *used) {
    int64_t y, m, d;
    if (n < 10 || !digits(p, n, 4, &y) || p[4] != '-' || !digits(p + 5, n - 5, 2, &m) || p[7] != '-' || !digits(p + 8, n - 8, 2, &d)) return false;
    static const int long_[] = { 31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (y < 1 || m < 1 || m > 12 || d < 1 || d > long_[m - 1]) return false;
    if (m == 2 && d == 29 && (y % 4 || (y % 100 == 0 && y % 400))) return false;
    int64_t a = m <= 2 ? y - 1 : y, era = a / 400, yoe = a - era * 400, doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    *days = era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
    *used = 10;
    return true;
}

bool read_stamp(const char *p, size_t n, int64_t *micros, bool *zone) {
    int64_t days, h = 0, m = 0, s = 0, part = 0;
    size_t i;
    *zone = false;
    if (!read_date(p, n, &days, &i)) return false;
    if (i < n) {
        if ((p[i] != ' ' && p[i] != 'T') || !digits(p + i + 1, n - i - 1, 2, &h)) return false;
        i += 3;
        if (i >= n || p[i] != ':' || !digits(p + i + 1, n - i - 1, 2, &m)) return false;
        i += 3;
        if (i < n && p[i] == ':') {
            if (!digits(p + i + 1, n - i - 1, 2, &s)) return false;
            i += 3;
            if (i < n && p[i] == '.') {
                int64_t worth = 100000;
                size_t from = ++i;
                for (; i < n && isdigit((unsigned char)p[i]); i++, worth /= 10) {
                    // More than microseconds would be lost.
                    if (!worth && p[i] != '0') return false;
                    part += (p[i] - '0') * worth;
                }
                if (i == from) return false;
            }
        }
    }
    if (h > 24 || m > 59 || s > 60) return false;
    int64_t off = 0;
    // Trino writes ` UTC` or ` +02:00`.
    if (i + 1 < n && p[i] == ' ' && (p[i + 1] == '+' || p[i + 1] == '-' || n - i == 4)) i++;
    if (n - i == 3 && !memcmp(p + i, "UTC", 3)) { *zone = true; i += 3; }
    else if (i < n && (p[i] == 'Z' || p[i] == 'z')) { *zone = true; i++; }
    else if (i < n && (p[i] == '+' || p[i] == '-')) {
        int64_t oh, om = 0, os = 0, sign = p[i] == '-' ? -1 : 1;
        if (!digits(p + i + 1, n - i - 1, 2, &oh)) return false;
        i += 3;
        if (i < n && p[i] == ':') i++;
        if (i < n) { if (!digits(p + i, n - i, 2, &om)) return false; i += 2; }
        if (i < n && p[i] == ':') { if (!digits(p + i + 1, n - i - 1, 2, &os)) return false; i += 3; }
        off = sign * (oh * 3600 + om * 60 + os);
        *zone = true;
    }
    if (i != n) return false;
    *micros = ((days * 86400 + h * 3600 + m * 60 + s) - off) * 1000000 + part;
    return true;
}

// ---- the forms that are text

static bool sheet_cell(Flow *f, const Cell *c, char apart) {
    Buf *o = &f->out;
    if (c->null) return true;
    // An empty text gets quotes, so it is not taken for a missing one.
    bool quote = c->len == 0 || isspace((unsigned char)c->data[0]) || isspace((unsigned char)c->data[c->len - 1]);
    for (size_t i = 0; i < c->len && !quote; i++) { char b = c->data[i]; quote = b == apart || b == '"' || b == '\n' || b == '\r'; }
    if (!quote) { buf_add(o, c->data, c->len); return true; }
    buf_add(o, "\"", 1);
    for (size_t from = 0;;) {
        const char *at = c->len > from ? memchr(c->data + from, '"', c->len - from) : NULL;
        size_t to = at ? (size_t)(at - c->data) + 1 : c->len;
        buf_add(o, c->data + from, to - from);
        buf_add(o, "\"", 1);
        if (!at) break;
        from = to;
    }
    return true;
}

static bool csv_begin(Flow *f, const Result *r) {
    (void)r;
    if (f->bare) return true;
    char apart = f->apart;
    for (uint32_t i = 0; i < f->columns; i++) {
        if (i) buf_add(&f->out, &apart, 1);
        Cell c = { f->names[i], strlen(f->names[i]), false, false, IT_IS_AS_USUAL };
        sheet_cell(f, &c, apart);
    }
    buf_add(&f->out, "\n", 1);
    return true;
}

static bool csv_row(Flow *f, const Result *r) {
    (void)r;
    char apart = f->apart;
    for (uint32_t i = 0; i < f->columns; i++) {
        if (i) buf_add(&f->out, &apart, 1);
        // A line with one missing value would be an empty line, which readers skip.
        if (f->columns == 1 && f->cells[i].null) buf_say(&f->out, "\"\"");
        else sheet_cell(f, &f->cells[i], apart);
    }
    buf_add(&f->out, "\n", 1);
    return true;
}

void json_text(Buf *o, const char *p, size_t n) {
    static const char hex[] = "0123456789abcdef";
    buf_add(o, "\"", 1);
    size_t from = 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)p[i];
        if (c >= 32 && c != '"' && c != '\\') continue;
        buf_add(o, p + from, i - from);
        from = i + 1;
        char out[6] = { '\\', (char)c };
        size_t size = 2;
        if (c == '\n') out[1] = 'n';
        else if (c == '\r') out[1] = 'r';
        else if (c == '\t') out[1] = 't';
        else if (c < 32) { memcpy(out, "\\u00", 4); out[4] = hex[c >> 4]; out[5] = hex[c & 15]; size = 6; }
        buf_add(o, out, size);
    }
    buf_add(o, p + from, n - from);
    buf_add(o, "\"", 1);
}

// Steps over one JSON value, or returns NULL when it is none.
const char *json_over(const char *p, const char *end, int deep) {
    while (p < end && isspace((unsigned char)*p)) p++;
    if (p >= end || deep > 200) return NULL;
    if (*p == '"') {
        for (p++; p < end && *p != '"'; p++) { if ((unsigned char)*p < 32) return NULL; if (*p == '\\' && ++p >= end) return NULL; }
        return p < end ? p + 1 : NULL;
    }
    if (*p == '{' || *p == '[') {
        char close = *p == '{' ? '}' : ']';
        p++;
        while (p < end && isspace((unsigned char)*p)) p++;
        if (p < end && *p == close) return p + 1;
        for (;;) {
            if (close == '}') {
                while (p < end && isspace((unsigned char)*p)) p++;
                if (p >= end || *p != '"' || !(p = json_over(p, end, deep + 1))) return NULL;
                while (p < end && isspace((unsigned char)*p)) p++;
                if (p >= end || *p++ != ':') return NULL;
            }
            if (!(p = json_over(p, end, deep + 1))) return NULL;
            while (p < end && isspace((unsigned char)*p)) p++;
            if (p >= end) return NULL;
            if (*p == close) return p + 1;
            if (*p++ != ',') return NULL;
        }
    }
    static const char *const words[] = { "true", "false", "null" };
    for (int i = 0; i < 3; i++) { size_t n = strlen(words[i]); if ((size_t)(end - p) >= n && !memcmp(p, words[i], n)) return p + n; }
    const char *from = p;
    while (p < end && strchr("+-.eE0123456789", *p) && *p) p++;
    return plain_number(from, (size_t)(p - from)) ? p : NULL;
}

bool is_json(const char *p, size_t n) {
    const char *stop = json_over(p, p + n, 0);
    while (stop && stop < p + n && isspace((unsigned char)*stop)) stop++;
    return stop == p + n;
}

bool is_truth(const Cell *c) {
    return (c->len == 1 && strchr("tf01", c->data[0])) || (c->len == 4 && !memcmp(c->data, "true", 4)) || (c->len == 5 && !memcmp(c->data, "false", 5));
}

// One word of a list without quotes around it.
static void list_word(Buf *o, const char *p, size_t n, int kind) {
    if (n == 4 && strncasecmp(p, "null", 4) == 0) buf_say(o, "null");
    else if (kind == KIND_BOOL && n == 1 && (*p == 't' || *p == 'f')) buf_say(o, *p == 't' ? "true" : "false");
    else if ((n == 4 && !memcmp(p, "true", 4)) || (n == 5 && !memcmp(p, "false", 5)) || ((kind == KIND_WHOLE || kind == KIND_REAL || kind == KIND_EXACT) && plain_number(p, n))) buf_add(o, p, n);
    else json_text(o, p, n);
}

// The way Postgres writes a list, such as {1,NULL,"a \"b\""}, as JSON.
static const char *list_of_postgres(Buf *o, const char *p, const char *end, int kind, int deep) {
    if (p >= end || *p != '{' || deep > 60) return NULL;
    buf_say(o, "[");
    if (++p < end && *p == '}') { buf_say(o, "]"); return p + 1; }
    for (;;) {
        if (p >= end) return NULL;
        if (*p == '{') { if (!(p = list_of_postgres(o, p, end, kind, deep + 1))) return NULL; }
        else if (*p == '"') {
            Buf one = { 0 };
            for (p++; p < end && *p != '"'; p++) { if (*p == '\\' && ++p >= end) break; buf_add(&one, p, 1); }
            if (p >= end) { free(one.data); return NULL; }
            p++;
            if (kind == KIND_JSON && is_json(one.data, one.len)) for (size_t i = 0; i < one.len; i++) buf_add(o, one.data[i] == '\n' || one.data[i] == '\r' ? " " : one.data + i, 1);
            else json_text(o, one.data ? one.data : "", one.len);
            free(one.data);
        } else {
            const char *from = p;
            while (p < end && *p != ',' && *p != '}') p++;
            list_word(o, from, (size_t)(p - from), kind);
        }
        if (p >= end) return NULL;
        if (*p == '}') { buf_say(o, "]"); return p + 1; }
        if (*p++ != ',') return NULL;
        buf_say(o, ", ");
    }
}

// The way ClickHouse writes lists, tuples and maps, such as ['a',NULL], (1,'b') and {'a':1}, as JSON.
static const char *list_of_clickhouse(Buf *o, const char *p, const char *end, bool name, int deep) {
    if (p >= end || deep > 60) return NULL;
    if (*p == '\'') {
        Buf one = { 0 };
        for (p++; p < end && *p != '\''; p++) {
            char c = *p;
            if (c == '\\') {
                if (++p >= end) break;
                c = *p == 'n' ? '\n' : *p == 't' ? '\t' : *p == 'r' ? '\r' : *p == 'b' ? '\b' : *p == 'f' ? '\f' : *p == '0' ? 0 : *p;
            }
            buf_add(&one, &c, 1);
        }
        if (p < end) json_text(o, one.data ? one.data : "", one.len);
        free(one.data);
        return p < end ? p + 1 : NULL;
    }
    if (*p == '[' || *p == '(' || *p == '{') {
        if (name) return NULL;
        char stop = *p == '[' ? ']' : *p == '(' ? ')' : '}';
        buf_say(o, stop == '}' ? "{" : "[");
        for (p++; p < end && *p == ' '; p++) {}
        while (p < end && *p != stop) {
            if (!(p = list_of_clickhouse(o, p, end, stop == '}', deep + 1))) return NULL;
            if (stop == '}') {
                if (p >= end || *p++ != ':') return NULL;
                buf_say(o, ": ");
                if (!(p = list_of_clickhouse(o, p, end, false, deep + 1))) return NULL;
            }
            if (p < end && *p == ',') {
                for (p++; p < end && *p == ' '; p++) {}
                // A tuple of one value ends with a comma.
                if (p < end && *p != stop) buf_say(o, ", ");
            } else if (p >= end || *p != stop) return NULL;
        }
        if (p >= end) return NULL;
        buf_say(o, stop == '}' ? "}" : "]");
        return p + 1;
    }
    const char *from = p;
    while (p < end && !strchr(",:])}", *p)) p++;
    if (p == from) return NULL;
    if (name) json_text(o, from, (size_t)(p - from)); else list_word(o, from, (size_t)(p - from), KIND_EXACT);
    return p;
}

// Whether a list could be written as one of JSON. What cannot be read that way stays text.
static bool json_list(Buf *o, const char *p, size_t n, const char *type) {
    size_t before = o->len;
    const char *end = p + n, *stop;
    if (*p == '{' && strstr(type, "[]")) {
        char base[64];
        snprintf(base, sizeof base, "%s", type);
        *strstr(base, "[") = 0;
        stop = list_of_postgres(o, p, end, kind_of(base), 0);
    } else stop = strstr(type, "[]") ? NULL : list_of_clickhouse(o, p, end, false, 0);
    if (stop == end) return true;
    o->len = before;
    return false;
}

// Whether a column holds texts only, other things as well, or was worked out in SQL and has a type from there.
enum { ONLY_TEXTS, MIXED, WORKED_OUT };
static int what_kind(const char *type) {
    static const char *const texts[] = { "string", "id", "null" }, *const others[] = { "number", "int64", "boolean", "bytes", "array", "object", "any" };
    int is = *type ? ONLY_TEXTS : WORKED_OUT;
    for (const char *p = type; *p;) {
        size_t n = strcspn(p, " |");
        bool text = false, other = n > 2 && !strncmp(p + n - 2, "[]", 2);
        for (size_t i = 0; !text && i < sizeof texts / sizeof *texts; i++) text = strlen(texts[i]) == n && !strncmp(p, texts[i], n);
        for (size_t i = 0; !text && !other && i < sizeof others / sizeof *others; i++) other = strlen(others[i]) == n && !strncmp(p, others[i], n);
        if (!text && !other) return WORKED_OUT;
        if (other) is = MIXED;
        p += n;
        p += strspn(p, " |");
    }
    return is;
}

// What a column of Convex holds, when that is one kind of value.
static int kind_of_document(const char *type) {
    static const struct { const char *name; int kind; } all[] = { { "number", KIND_REAL }, { "int64", KIND_WHOLE }, { "boolean", KIND_BOOL }, { "bytes", KIND_BYTES }, { "object", KIND_JSON }, { "array", KIND_JSON } };
    size_t n = strcspn(type, " ");
    if (type[n] && strcmp(type + n, " | null")) return KIND_TEXT;
    if (n > 2 && !strncmp(type + n - 2, "[]", 2)) return KIND_JSON;
    for (size_t i = 0; i < sizeof all / sizeof *all; i++) if (strlen(all[i].name) == n && !strncmp(type, all[i].name, n)) return all[i].kind;
    return KIND_TEXT;
}

int flow_kind(const Flow *f, uint32_t column) {
    const Cell *c = &f->cells[column];
    if (!c->is || c->null) return f->kinds[column];
    return c->is == IT_IS_NUMBER ? KIND_REAL : c->is == IT_IS_WHOLE || c->is == IT_IS_DIGITS ? KIND_WHOLE : c->is == IT_IS_TRUTH ? KIND_BOOL : KIND_TEXT;
}

static bool is_special(const char *p, size_t n) { return (n == 3 && !memcmp(p, "NaN", 3)) || (n == 8 && !memcmp(p, "Infinity", 8)) || (n == 9 && !memcmp(p, "-Infinity", 9)); }

// Whether a column can hold this kind of value, by the words for its type.
static bool can_hold(const char *type, const char *word) {
    for (const char *p = type; *p;) {
        size_t n = strcspn(p, " |");
        if ((n == 3 && !strncmp(p, "any", 3)) || (strlen(word) == n && !strncmp(p, word, n)) || (*word == 'a' && n > 2 && !strncmp(p + n - 2, "[]", 2))) return true;
        p += n;
        p += strspn(p, " |");
    }
    return false;
}

// Finds out what a value of Convex is from the way it is written, and leaves the plain text of it.
static void settle_document(Cell *c, char *p, const char *type) {
    size_t n = c->len;
    int kind = what_kind(type);
    c->is = kind == WORKED_OUT ? IT_IS_AS_USUAL : IT_IS_TEXT;
    if (c->null || kind != MIXED) return;
    bool number = can_hold(type, "number"), whole = can_hold(type, "int64"), text = can_hold(type, "string") || can_hold(type, "id");
    if (text && n >= 2 && *p == '"' && p[n - 1] == '"' && is_json(p, n)) {
        Buf plain = { 0 };
        json_plain(&plain, p + 1, n - 2);
        // It never gets longer without its quotes.
        memcpy(p, plain.data ? plain.data : "", plain.len);
        c->len = plain.len;
        free(plain.data);
    } else if (whole && n > 1 && p[n - 1] == 'n' && plain_number(p, n - 1)) { c->is = IT_IS_WHOLE; c->len = n - 1; }
    // Where nothing but whole numbers can be, digits say enough.
    else if ((number || whole) && plain_number(p, n)) c->is = number ? IT_IS_NUMBER : IT_IS_DIGITS;
    else if (number && is_special(p, n)) c->is = IT_IS_NUMBER;
    else if (can_hold(type, "boolean") && ((n == 4 && !memcmp(p, "true", 4)) || (n == 5 && !memcmp(p, "false", 5)))) c->is = IT_IS_TRUTH;
    else if (can_hold(type, "bytes") && n >= 3 && !memcmp(p, "x'", 2) && p[n - 1] == '\'') c->is = IT_IS_BYTES;
    else if (n && (*p == '{' ? can_hold(type, "object") : *p == '[' && can_hold(type, "array")) && is_json(p, n)) c->is = IT_IS_JSON;
}

static unsigned char half(char c) { return (unsigned char)(c <= '9' ? c - '0' : (c | 32) - 'a' + 10); }

static void in_64(Buf *o, const unsigned char *data, size_t n) {
    buf_room(o, n * 4 / 3 + 8);
    o->len += (size_t)EVP_EncodeBlock((unsigned char *)o->data + o->len, data, (int)n);
}

// JSON has no int64, no bytes, no NaN and no end, so they stand there the way Convex itself writes them. Nothing of a
// document is lost that way, also when it comes back from the file.
static void document_cell(Buf *o, const Cell *c) {
    switch (c->is) {
        case IT_IS_NUMBER: {
            if (plain_number(c->data, c->len)) { buf_add(o, c->data, c->len); return; }
            double v = *c->data == 'N' ? (double)NAN : *c->data == '-' ? -(double)INFINITY : (double)INFINITY;
            unsigned char eight[8];
            memcpy(eight, &v, 8);
            buf_say(o, "{\"$float\":\"");
            in_64(o, eight, 8);
            buf_say(o, "\"}");
            return;
        }
        case IT_IS_WHOLE: {
            char digits[32];
            snprintf(digits, sizeof digits, "%.*s", (int)c->len, c->data);
            uint64_t v = (uint64_t)strtoll(digits, NULL, 10);
            unsigned char eight[8];
            // The smallest byte comes first, whatever this computer does.
            for (int i = 0; i < 8; i++) eight[i] = (unsigned char)(v >> i * 8);
            buf_say(o, "{\"$integer\":\"");
            in_64(o, eight, 8);
            buf_say(o, "\"}");
            return;
        }
        case IT_IS_BYTES: {
            size_t n = (c->len - 3) / 2;
            unsigned char *data = malloc(n + 1);
            if (!data) abort();
            for (size_t i = 0; i < n; i++) data[i] = (unsigned char)(half(c->data[2 + i * 2]) << 4 | half(c->data[3 + i * 2]));
            buf_say(o, "{\"$bytes\":\"");
            in_64(o, data, n);
            buf_say(o, "\"}");
            free(data);
            return;
        }
        case IT_IS_DIGITS: case IT_IS_TRUTH: buf_add(o, c->data, c->len); return;
        case IT_IS_JSON: for (size_t i = 0; i < c->len; i++) { char b = c->data[i]; buf_add(o, b == '\n' || b == '\r' ? " " : &b, 1); } return;
        default: json_text(o, c->data, c->len);
    }
}

static bool is_json_null(const char *p, size_t n) {
    while (n && isspace((unsigned char)*p)) { p++; n--; }
    while (n && isspace((unsigned char)p[n - 1])) n--;
    return n == 4 && !memcmp(p, "null", 4);
}

static void json_cell(Buf *o, const Cell *c, int kind, const char *type, char engine) {
    if (c->null) buf_say(o, "null");
    // Trino and DuckDB hand lists out as JSON already, and a vector of MySQL looks like one.
    else if (kind == KIND_NESTED && (engine == 'r' || engine == 'm' || engine == 'd') && is_json(c->data, c->len)) buf_add(o, c->data, c->len);
    else if (kind == KIND_NESTED && c->len && json_list(o, c->data, c->len, type)) return;
    else if ((kind == KIND_WHOLE || kind == KIND_REAL || kind == KIND_EXACT) && plain_number(c->data, c->len)) buf_add(o, c->data, c->len);
    else if (kind == KIND_BOOL && is_truth(c)) buf_say(o, c->data[0] == 't' || c->data[0] == '1' ? "true" : "false");
    else if (c->raw && plain_number(c->data, c->len)) buf_add(o, c->data, c->len);
    else if (kind == KIND_JSON && is_json(c->data, c->len)) {
        // One line stays one line.
        for (size_t i = 0; i < c->len; i++) { char b = c->data[i]; buf_add(o, b == '\n' || b == '\r' ? " " : &b, 1); }
    } else json_text(o, c->data, c->len);
}

typedef struct { Buf *keys; } Json;

static bool json_begin(Flow *f, const Result *r) {
    (void)r;
    Json *j = calloc(1, sizeof *j);
    if (!j || !(j->keys = calloc(f->columns ? f->columns : 1, sizeof *j->keys))) abort();
    f->own = j;
    for (uint32_t i = 0; i < f->columns; i++) {
        // Two columns of one name would become one value.
        int twins = 1;
        for (uint32_t k = 0; k < i; k++) twins += strcmp(f->names[k], f->names[i]) == 0;
        size_t n = strlen(f->names[i]) + 16;
        char *name = malloc(n);
        if (!name) abort();
        if (twins > 1) snprintf(name, n, "%s_%d", f->names[i], twins); else snprintf(name, n, "%s", f->names[i]);
        buf_say(&j->keys[i], i ? ", " : "{");
        json_text(&j->keys[i], name, strlen(name));
        buf_say(&j->keys[i], ": ");
        free(name);
    }
    if (f->which == FORM_JSON) buf_say(&f->out, "[");
    return true;
}

static bool json_row(Flow *f, const Result *r) {
    (void)r;
    Json *j = f->own;
    if (f->which == FORM_JSON) buf_say(&f->out, f->rows ? ",\n  " : "\n  ");
    bool first = true;
    for (uint32_t i = 0; i < f->columns; i++) {
        // A field that a document does not have is not there either.
        if (f->cells[i].is == IT_IS_ABSENT) continue;
        if (first && i) { buf_say(&f->out, "{"); buf_add(&f->out, j->keys[i].data + 2, j->keys[i].len - 2); } else buf_add(&f->out, j->keys[i].data, j->keys[i].len);
        first = false;
        const Cell *c = &f->cells[i];
        bool cross = is_cross(f->path);
        if (cross && f->exact && c->is == IT_IS_DIGITS && !c->null) {
            // From Convex into Convex an int64 stays one.
            Cell whole = *c;
            whole.is = IT_IS_WHOLE;
            document_cell(&f->out, &whole);
        } else if (c->is && !c->null && (!cross || f->exact)) document_cell(&f->out, c);
        else if (c->is && !c->null && c->is != IT_IS_TEXT && c->is != IT_IS_BYTES && (c->is == IT_IS_JSON || c->is == IT_IS_TRUTH || plain_number(c->data, c->len))) {
            // Another database would not know the ways of Convex, but what is a number, a list or a text stays one.
            for (size_t k = 0; k < c->len; k++) buf_add(&f->out, c->data[k] == '\n' || c->data[k] == '\r' ? " " : c->data + k, 1);
        } else if (c->is && !c->null) json_text(&f->out, c->data, c->len);
        else {
            json_cell(&f->out, c, f->kinds[i], f->types[i], f->engine);
            // On the way to another database a null that is JSON itself has a space behind it, and one that means no value has none.
            if (cross && !c->null && f->kinds[i] == KIND_JSON && is_json_null(c->data, c->len)) buf_say(&f->out, " ");
        }
    }
    if (first) buf_say(&f->out, "{");
    buf_say(&f->out, f->which == FORM_JSON ? "}" : "}\n");
    return true;
}

static bool json_end(Flow *f, const Result *r) {
    (void)r;
    if (f->which == FORM_JSON) buf_say(&f->out, f->rows ? "\n]\n" : "]\n");
    return true;
}

static void json_drop(Flow *f) {
    Json *j = f->own;
    if (!j) return;
    for (uint32_t i = 0; i < f->columns; i++) free(j->keys[i].data);
    free(j->keys);
    free(j);
    f->own = NULL;
}

static void mark_cell(Buf *o, const char *p, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (p[i] == '|') buf_say(o, "\\|");
        else if (p[i] == '\n') buf_say(o, "<br>");
        else if (p[i] != '\r') buf_add(o, p + i, 1);
    }
}

static bool mark_begin(Flow *f, const Result *r) {
    (void)r;
    for (uint32_t i = 0; i < f->columns; i++) { buf_say(&f->out, "| "); mark_cell(&f->out, f->names[i], strlen(f->names[i])); buf_say(&f->out, " "); }
    buf_say(&f->out, "|\n");
    for (uint32_t i = 0; i < f->columns; i++) buf_say(&f->out, f->kinds[i] == KIND_WHOLE || f->kinds[i] == KIND_REAL || f->kinds[i] == KIND_EXACT ? "| ---: " : "| --- ");
    buf_say(&f->out, "|\n");
    return true;
}

static bool mark_row(Flow *f, const Result *r) {
    (void)r;
    for (uint32_t i = 0; i < f->columns; i++) { buf_say(&f->out, "| "); if (!f->cells[i].null) mark_cell(&f->out, f->cells[i].data, f->cells[i].len); buf_say(&f->out, " "); }
    buf_say(&f->out, "|\n");
    return true;
}

static void sql_name(Buf *o, const char *name, char engine) {
    char quote = engine == 'm' || engine == 'c' ? '`' : '"';
    buf_add(o, &quote, 1);
    for (; *name; name++) {
        if (*name == quote) buf_add(o, engine == 'c' ? "\\" : &quote, 1);
        if (*name == '\\' && engine == 'c') buf_add(o, "\\", 1);
        buf_add(o, name, 1);
    }
    buf_add(o, &quote, 1);
}

// The same in the SQL that is understood for Convex. json() says that a value is meant where a text would do as well.
static bool document_sql(Buf *o, const Cell *c) {
    Buf plain = { 0 };
    // A text that reads like another kind of value says that it is one.
    static const char *const words[] = { "true", "false", "null", "nan" };
    bool alike = false;
    if (c->is == IT_IS_TEXT && !c->null) {
        alike = c->len && *c->data && strchr("[{\"", *c->data) != NULL;
        for (size_t i = 0; i < sizeof words / sizeof *words && !alike; i++) alike = strlen(words[i]) == c->len && !strncasecmp(c->data, words[i], c->len);
        if (!alike) return false;
    }
    if (c->is == IT_IS_WHOLE || c->is == IT_IS_DIGITS) { buf_say(o, "int64("); buf_add(o, c->data, c->len); buf_say(o, ")"); return true; }
    bool number = c->is == IT_IS_NUMBER && plain_number(c->data, c->len) && !(c->data[0] == '-' && strspn(c->data, "-0.") == c->len);
    if (c->is == IT_IS_ABSENT) { buf_say(o, "unset()"); return true; }
    // A null alone means no field in an insert, as if the column was not named.
    if (c->null) { buf_say(o, "json('null')"); return true; }
    if (!c->is) return false;
    if (c->is == IT_IS_BYTES || number) { buf_add(o, c->data, c->len); return true; }
    if (c->is == IT_IS_NUMBER && plain_number(c->data, c->len)) buf_say(&plain, "{\"$float\":\"AAAAAAAAAIA=\"}"); else document_cell(&plain, c);
    buf_say(o, "json('");
    for (size_t i = 0; i < plain.len; i++) { if (plain.data[i] == '\'') buf_add(o, "'", 1); buf_add(o, plain.data + i, 1); }
    buf_say(o, "')");
    free(plain.data);
    return true;
}

static void sql_cell(Buf *o, const Cell *c, int kind, char engine) {
    if (c->null) { buf_say(o, "null"); return; }
    // SQL of SQLite ends at a zero, also inside of a text.
    if (engine == 's' && !c->raw && c->len && memchr(c->data, 0, c->len)) {
        buf_say(o, "cast(x'");
        buf_room(o, c->len * 2 + 1);
        hex_of(o->data + o->len, (const unsigned char *)c->data, c->len);
        o->len += c->len * 2;
        buf_say(o, "' as text)");
        return;
    }
    // The ways to write no bytes and no end, which have no literal of their own.
    if (c->raw && engine == 'm' && c->len == 2) { buf_say(o, "''"); return; }
    if (c->raw && engine == 's' && c->len >= 3 && !strncasecmp(c->data + c->len - 3, "inf", 3)) { buf_say(o, c->data[0] == '-' ? "-9e999" : "9e999"); return; }
    if (c->raw || (kind == KIND_NESTED && engine == 'c') || (kind == KIND_BOOL && engine == 't' && is_truth(c)) || ((kind == KIND_WHOLE || kind == KIND_REAL || kind == KIND_EXACT) && plain_number(c->data, c->len))) {
        buf_add(o, c->data, c->len);
        return;
    }
    if (kind == KIND_NESTED && engine == 'm' && vector_hex(o, c->data, c->len)) return;
    bool slashes = engine == 'm' || engine == 'c';
    // A space makes datetime and smalldatetime depend on the login's DATEFORMAT.
    bool stamp = engine == 't' && kind == KIND_STAMP && c->len > 10 && c->data[10] == ' ';
    buf_say(o, kind == KIND_BITS && engine == 'm' ? "b'" : engine == 't' ? "N'" : "'");
    for (size_t i = 0; i < c->len; i++) {
        char b = stamp && i == 10 ? 'T' : c->data[i];
        if (b == '\'') buf_add(o, "'", 1);
        if (b == '\\' && slashes) buf_add(o, "\\", 1);
        buf_add(o, &b, 1);
    }
    buf_add(o, "'", 1);
}

static void in_sql_quotes(Buf *o, const char *p, size_t n) {
    buf_say(o, "'");
    for (size_t i = 0; i < n; i++) { if (p[i] == '\'') buf_add(o, "'", 1); buf_add(o, p + i, 1); }
    buf_say(o, "'");
}

// Trino turns no text into anything else by itself, so every value says what it is.
static void trino_cell(Buf *o, const Cell *c, int kind, const char *type) {
    const char *before = "", *after = "";
    if (c->null) { buf_say(o, "null"); return; }
    if (kind == KIND_WHOLE || kind == KIND_REAL || kind == KIND_EXACT) {
        if (plain_number(c->data, c->len)) { buf_add(o, c->data, c->len); return; }
        if (c->len == 3 && !memcmp(c->data, "NaN", 3)) { buf_say(o, "nan()"); return; }
        if (c->len >= 8 && !memcmp(c->data + c->len - 8, "Infinity", 8)) { buf_say(o, c->data[0] == '-' ? "-infinity()" : "infinity()"); return; }
    }
    if (kind == KIND_BOOL && is_truth(c)) { buf_say(o, c->data[0] == 't' || c->data[0] == '1' ? "true" : "false"); return; }
    if (kind == KIND_BYTES && c->len >= 2 && !memcmp(c->data, "\\x", 2)) { buf_say(o, "X'"); buf_add(o, c->data + 2, c->len - 2); buf_say(o, "'"); return; }
    if (kind == KIND_DATE) before = "date ";
    else if (kind == KIND_STAMP || kind == KIND_MOMENT) before = "timestamp ";
    else if (begins(type, "time(") || begins(type, "time ") || !strcasecmp(type, "time")) before = "time ";
    else if (kind == KIND_JSON) { before = "json_parse("; after = ")"; }
    else if (kind == KIND_NESTED) {
        Buf json = { 0 }, list = { 0 }, why = { 0 };
        bool fits = trino_placed(&list, type, c->data, c->len, &why);
        buf_say(&json, "json_parse(");
        in_sql_quotes(&json, fits ? list.data : c->data, fits ? list.len : c->len);
        free(list.data);
        free(why.data);
        buf_add(&json, ")", 2);
        trino_from_json(o, json.data, type);
        free(json.data);
        return;
    }
    else if (begins(type, "interval")) { before = "interval "; after = strcasestr(type, "month") ? " year to month" : " day to second"; }
    else if (*type && !begins(type, "varchar") && strcasecmp(type, "unknown") != 0) before = "cast(";
    buf_say(o, before);
    in_sql_quotes(o, c->data, c->len);
    if (begins(before, "cast(")) { buf_say(o, " as "); buf_say(o, type); buf_say(o, ")"); }
    buf_say(o, after);
}

// DuckDB makes most values out of their text by itself, but reads a list or bytes in a way of its own.
static bool duck_cell(Buf *o, const Cell *c, int kind, const char *type) {
    if (c->null) return false;
    if (kind == KIND_BYTES && c->len >= 2 && !memcmp(c->data, "\\x", 2)) { buf_say(o, "from_hex('"); buf_add(o, c->data + 2, c->len - 2); buf_say(o, "')"); return true; }
    if (kind != KIND_NESTED) return false;
    in_sql_quotes(o, c->data, c->len);
    buf_say(o, "::json::");
    buf_say(o, type);
    return true;
}

static bool sql_begin(Flow *f, const Result *r) { (void)r; if (f->head) buf_say(&f->out, f->head); return true; }

static bool sql_row(Flow *f, const Result *r) {
    Buf *o = &f->out;
    bool trino = f->engine == 'r';
    // A statement of Trino has room for a million letters. What is flushed is not in `out` any more, so it is counted here.
    if (f->rows % 500 == 0 || (trino && f->said > 700000)) {
        f->said = 0;
        if (f->rows) buf_say(o, ";\n");
        buf_say(o, "insert into ");
        buf_say(o, f->name);
        buf_say(o, " (");
        for (uint32_t i = 0; i < f->columns; i++) { if (i) buf_say(o, ", "); sql_name(o, f->names[i], f->engine); }
        buf_say(o, ") values\n");
    } else buf_say(o, ",\n");
    size_t from = o->len;
    // A row that is the only value would be taken for the whole line.
    buf_say(o, trino && f->columns == 1 ? "  row(" : "  (");
    for (uint32_t i = 0; i < f->columns; i++) {
        const Cell *c = &f->cells[i];
        if (i) buf_say(o, ", ");
        if (trino) { trino_cell(o, c, f->kinds[i], f->types[i]); continue; }
        if (r->documents && f->engine == 's' && document_sql(o, c)) continue;
        if (f->engine == 'd' && duck_cell(o, c, f->kinds[i], f->types[i])) continue;
        sql_cell(o, c, f->kinds[i], f->engine);
    }
    buf_say(o, ")");
    f->said += o->len - from;
    return true;
}

static bool sql_end(Flow *f, const Result *r) { (void)r; if (f->rows) buf_say(&f->out, ";\n"); return true; }

static const Form csv_form = { csv_begin, csv_row, NULL, NULL }, json_form = { json_begin, json_row, json_end, json_drop },
    mark_form = { mark_begin, mark_row, NULL, NULL }, sql_form = { sql_begin, sql_row, sql_end, NULL };

// ---- the way through

Flow *flow_new(uint32_t which, char engine, const char *path, const char *name) {
    static const Form *const forms[FORMS] = { &csv_form, &csv_form, &json_form, &json_form, &mark_form, &sql_form, &sheet_form, &parquet_form };
    if (which >= FORMS) return NULL;
    Flow *f = calloc(1, sizeof *f);
    if (!f) abort();
    f->form = forms[which];
    f->which = which;
    f->engine = engine;
    f->apart = which == FORM_TSV ? '\t' : ',';
    f->path = copy_text(path);
    f->name = copy_text(name);
    f->fd = -1;
    size_t n = strlen(path) + 8;
    f->part = malloc(n);
    if (!f->part) abort();
    snprintf(f->part, n, "%s.part", path);
    return f;
}

static void forget(Flow *f) {
    if (f->own && f->form->drop) f->form->drop(f);
    f->own = NULL;
    for (uint32_t i = 0; i < f->columns; i++) { free(f->names[i]); free(f->types[i]); }
    free(f->names);
    free(f->types);
    free(f->cells);
    free(f->starts);
    free(f->kinds);
    f->names = f->types = NULL;
    f->cells = NULL;
    f->starts = NULL;
    f->kinds = NULL;
    f->out.len = f->row.len = 0;
    f->rows = f->written = 0;
    f->columns = 0;
}

void flow_free(Flow *f) {
    if (!f) return;
    forget(f);
    if (is_cross(f->path)) cross_wrote(f->path, "The rows were not read to their end.");
    else if (f->fd >= 0 && !f->shown) { close(f->fd); unlink(f->part); }
    free(f->out.data);
    free(f->row.data);
    free(f->coming);
    free(f->path);
    free(f->part);
    free(f->name);
    free(f->problem);
    free(f->note);
    if (f->picked) for (uint32_t i = 0; i < f->picks; i++) free(f->picked[i]);
    free(f->picked);
    free(f->pick);
    free(f->head);
    free(f);
}

void flow_pick(Flow *f, const uint32_t *columns, size_t n) {
    if (!n) return;
    f->pick = malloc(n * sizeof *f->pick);
    if (!f->pick) abort();
    memcpy(f->pick, columns, n * sizeof *f->pick);
    f->picks = (uint32_t)n;
}

bool flow_again(Flow *f) {
    if (f->shown || is_cross(f->path) || f->problem) return false;
    if (f->pick && !f->picked && f->names && f->rows) {
        f->picked = calloc(f->picks, sizeof *f->picked);
        if (!f->picked) abort();
        for (uint32_t i = 0; i < f->picks; i++) f->picked[i] = copy_text(f->names[i]);
    }
    f->out.len = f->row.len = 0;
    f->rows = f->written = 0;
    return true;
}

void flow_columns(Flow *f, uint32_t columns) {
    forget(f);
    // Every column comes in, and those that were picked go out.
    size_t n = columns ? columns : 1;
    f->starts = calloc(n, sizeof *f->starts);
    f->coming = realloc(f->coming, n * sizeof *f->coming);
    f->columns = f->pick ? f->picks : columns;
    n = f->columns ? f->columns : 1;
    f->cells = calloc(n, sizeof *f->cells);
    f->kinds = calloc(n, 1);
    f->names = calloc(n, sizeof *f->names);
    f->types = calloc(n, sizeof *f->types);
    if (!f->cells || !f->starts || !f->kinds || !f->coming || !f->names || !f->types) abort();
    if (f->fd >= 0 && !f->shown && !is_cross(f->path)) close(f->fd);
    f->fd = -1;
}

// The types are only known once the first row is there, or none came at all.
static bool begin(Flow *f, const Result *r) {
    for (uint32_t i = 0; i < f->columns; i++) {
        uint32_t at = f->pick ? f->pick[i] : i;
        for (uint32_t k = 0; f->picked && k < r->columns; k++) if (!strcmp(f->picked[i], r->called && r->called[k] ? r->called[k] : r->names[k]) || !strcmp(f->picked[i], r->names[k])) f->pick[i] = at = k;
        if (at >= r->columns) return flow_fail(f, "The columns are not the ones they were.");
        // SQL and other databases get the names that SQL has, and a file the real ones.
        bool real = r->called && r->called[at] && f->form != &sql_form && !is_cross(f->path);
        f->names[i] = copy_text(real ? r->called[at] : r->names[at]);
        f->types[i] = copy_text(r->types[at]);
        f->kinds[i] = (uint8_t)(r->documents && what_kind(f->types[i]) != WORKED_OUT ? kind_of_document(f->types[i]) : kind_in(f->types[i], f->engine));
    }
    if (f->shown) { f->fd = 0; return !f->form->begin || f->form->begin(f, r); }
    f->fd = is_cross(f->path) ? cross_write(f->path) : open(f->part, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
    if (f->fd < 0) {
        char why[300];
        snprintf(why, sizeof why, "The file could not be made. %s.", strerror(errno));
        return flow_fail(f, why);
    }
    return !f->form->begin || f->form->begin(f, r);
}

void flow_value(Flow *f, Result *r, const char *data, size_t len, bool null) {
    uint32_t i = r->filled;
    f->starts[i] = f->row.len;
    f->coming[i] = (Cell){ NULL, null ? 0 : len, null, r->raw, r->lacks ? IT_IS_ABSENT : IT_IS_AS_USUAL };
    r->raw = r->lacks = false;
    if (!null) buf_add(&f->row, data, len);
    // Something to point at, even when the text is empty.
    buf_add(&f->row, "", 1);
    if (++r->filled < r->columns) return;
    r->filled = 0;
    for (uint32_t k = 0; k < f->columns; k++) {
        uint32_t at = f->pick ? f->pick[k] : k;
        if (at >= r->columns) { flow_fail(f, "The columns are not the ones they were."); break; }
        f->cells[k] = f->coming[at];
        f->cells[k].data = f->row.data + f->starts[at];
        if (r->documents && !f->cells[k].is) settle_document(&f->cells[k], f->row.data + f->starts[at], r->types[at] ? r->types[at] : "");
    }
    bool ok = !f->problem && (f->fd >= 0 || begin(f, r)) && f->form->row(f, r);
    f->row.len = 0;
    f->rows++;
    r->rows++;
    if (ok && f->out.len >= PIECE) ok = flow_push(f);
    if (!ok) r->truncated = true;
}

static bool same(const char *a, const char *b) {
    struct stat x, y;
    return stat(a, &x) == 0 && stat(b, &y) == 0 && x.st_ino == y.st_ino && x.st_dev == y.st_dev;
}

// Gives the finished file its name. One that appeared there meanwhile is left alone.
static bool settle(Flow *f) {
    const char *slash = strrchr(f->path, '/'), *dot = strrchr(f->path, '.');
    size_t head = dot && dot > slash + 1 ? (size_t)(dot - f->path) : strlen(f->path), n = strlen(f->path) + 16;
    char *path = malloc(n);
    if (!path) abort();
    for (int i = 1; i < 1000; i++) {
        if (i == 1) snprintf(path, n, "%s", f->path);
        else snprintf(path, n, "%.*s %d%s", (int)head, f->path, i, f->path + head);
        bool there = link(f->part, path) != 0 && errno == EEXIST;
        if (there) continue;
        // Some disks have no second names for a file. Then it is looked for first.
        bool ok = same(f->part, path) ? unlink(f->part) == 0 : access(path, F_OK) != 0 && rename(f->part, path) == 0;
        if (!ok) break;
        free(f->path);
        f->path = path;
        return true;
    }
    free(path);
    return flow_fail(f, "The file could not get its name.");
}

void flow_end(Flow *f, Result *r) {
    bool ok = r->status == BQL_OK && !f->problem;
    if (ok && !r->columns) ok = flow_fail(f, "This statement gave no rows to write.");
    ok = ok && (f->fd >= 0 || begin(f, r)) && (!f->form->end || f->form->end(f, r)) && flow_push(f);
    if (is_cross(f->path)) {
        cross_wrote(f->path, ok ? NULL : r->error ? r->error : f->problem ? f->problem : "");
        f->fd = -1;
    }
    if (ok && f->fd >= 0 && fsync(f->fd) != 0) ok = flow_fail(f, "The file could not be written to the disk.");
    if (f->fd >= 0) {
        close(f->fd);
        f->fd = -1;
        if (!ok || !settle(f)) { ok = false; unlink(f->part); }
    }
    r->affected = f->rows;
    r->written = f->written;
    r->rows = 0;
    r->filled = 0;
    r->truncated = false;
    if (f->problem && r->status == BQL_OK) result_fail(r, BQL_ERROR, f->problem);
    if (!ok) return;
    free(r->command);
    r->command = copy_text(f->path);
    if (f->note) { free(r->hint); r->hint = copy_text(f->note); }
}

void flow_show(Flow *f, Result *r) {
    if (f->fd < 0 && !begin(f, r)) return;
    if (f->form->end) f->form->end(f, r);
}
