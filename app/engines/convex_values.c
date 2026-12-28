// Values between Convex and SQLite. See `convex.h`.
#include "convex.h"

#include <locale.h>
#include <math.h>
#include <openssl/evp.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <wctype.h>
#ifdef __APPLE__
#include <xlocale.h>
#endif

const char convex_missing[] = "__CONVEX_PLACEHOLDER_undefined_I23atX0jcndVbFgXoQZffsih7eAqktCyFjgUuAeNBtfr3ySOljPSPSEOPFgprkdBO3zXNiGEJxmJ5ZFPc5C5qKesG80QRPvlJe8vgSxAt9feLTwxTg4PHfVwUaTEJU67FDwldWmTxp1guMPwxQ2jOuhEryTBf3mQ";

// ---- how Convex writes what JSON has no word for

typedef struct { uint32_t kind; Json text; } Marked;

// The only field of an object like `{"$integer":"…"}`, or nothing for any other object.
static Marked marked(Json v) {
    static const struct { const char *name; uint32_t kind; } all[] = { { "$integer", IS_WHOLE }, { "$float", IS_REAL }, { "$bytes", IS_BYTES } };
    Marked none = { 0 };
    if (json_kind(v) != '{' || !json_into(&v, '{') || !json_more(&v, '}')) return none;
    if (v.end - v.p < 2 || v.p[0] != '"' || v.p[1] != '$') return none;
    Json key = json_next(&v), value = json_next(&v);
    if (json_kind(value) != '"' || json_more(&v, '}')) return none;
    for (size_t i = 0; i < sizeof all / sizeof *all; i++) if (json_is(key, all[i].name)) return (Marked){ all[i].kind, value };
    return none;
}

static unsigned char *unpacked(Json text, size_t *n) {
    size_t len = (size_t)(text.end - text.p) - 2;
    const char *p = text.p + 1;
    *n = 0;
    unsigned char *out = malloc(len / 4 * 3 + 4);
    if (!out) abort();
    if (len % 4) { free(out); return NULL; }
    int got = len ? EVP_DecodeBlock(out, (const unsigned char *)p, (int)len) : 0;
    if (got < 0) { free(out); return NULL; }
    for (size_t i = len; i && p[i - 1] == '=' && got; i--) got--;
    *n = (size_t)got;
    return out;
}

void convex_unpack(Buf *out, Json v) {
    Marked m = marked(v);
    size_t n;
    unsigned char *b = m.kind == IS_BYTES ? unpacked(m.text, &n) : NULL;
    if (b) buf_add(out, b, n);
    free(b);
}

static void packed(Buf *out, const char *name, const void *data, size_t n) {
    buf_say(out, "{\"");
    buf_say(out, name);
    buf_say(out, "\":\"");
    buf_room(out, n / 3 * 4 + 8);
    out->len += (size_t)EVP_EncodeBlock((unsigned char *)out->data + out->len, data, (int)n);
    buf_say(out, "\"}");
}

void convex_bytes(Buf *out, const unsigned char *data, size_t n) { packed(out, "$bytes", n ? (const void *)data : "", n); }

void convex_whole(Buf *out, int64_t v) {
    unsigned char b[8];
    for (int i = 0; i < 8; i++) b[i] = (unsigned char)((uint64_t)v >> (8 * i));
    packed(out, "$integer", b, 8);
}

// The shortest digits that give the same number again.
static void digits(char *to, size_t room, double v) {
    for (int most = 15; most <= 17; most++) {
        snprintf(to, room, "%.*g", most, v);
        if (strtod(to, NULL) == v) return;
    }
}

void convex_real(Buf *out, double v) {
    if (isfinite(v) && (v != 0 || !signbit(v))) {
        char text[40];
        digits(text, sizeof text, v);
        buf_say(out, text);
        return;
    }
    uint64_t bits;
    unsigned char b[8];
    if (isnan(v)) bits = 0x7FF8000000000000u; else memcpy(&bits, &v, 8);
    for (int i = 0; i < 8; i++) b[i] = (unsigned char)(bits >> (8 * i));
    packed(out, "$float", b, 8);
}

static uint64_t eight(Json text) {
    size_t n;
    uint64_t v = 0;
    unsigned char *b = unpacked(text, &n);
    for (size_t i = 0; b && n == 8 && i < 8; i++) v |= (uint64_t)b[i] << (8 * i);
    free(b);
    return v;
}

static double real_of(Json v, Marked m) {
    if (m.kind == IS_REAL) {
        uint64_t bits = eight(m.text);
        double d;
        memcpy(&d, &bits, 8);
        return d;
    }
    // Other databases write a number out in full, and 1e300 has 301 digits.
    char text[64], *all = text;
    size_t n = (size_t)(v.end - v.p);
    if (n >= sizeof text && !(all = malloc(n + 1))) abort();
    memcpy(all, v.p, n);
    all[n] = 0;
    double d = strtod(all, NULL);
    if (all != text) free(all);
    return d;
}

uint32_t convex_kind(Json v) {
    switch (json_kind(v)) {
        case 0: return 0;
        case 'n': return IS_NULL;
        case 't': case 'f': return IS_YES;
        case '"': return IS_TEXT;
        case '[': return IS_LIST;
        case '{': { uint32_t kind = marked(v).kind; return kind ? kind : IS_OBJECT; }
    }
    return IS_REAL;
}

// ---- what the schema says

uint32_t convex_holds(Json type) {
    static const struct { const char *name; uint32_t kind; } all[] = { { "null", IS_NULL }, { "number", IS_REAL }, { "bigint", IS_WHOLE }, { "boolean", IS_YES }, { "string", IS_TEXT },
        { "bytes", IS_BYTES }, { "array", IS_LIST }, { "object", IS_OBJECT }, { "record", IS_OBJECT }, { "id", IS_TEXT } };
    static const char *const names[] = { "type", "value" };
    Json f[2], at = type;
    if (!json_fields(&at, names, f, 2)) return IS_ANY;
    for (size_t i = 0; i < sizeof all / sizeof *all; i++) if (json_is(f[0], all[i].name)) return all[i].kind;
    if (json_is(f[0], "literal")) return convex_kind(f[1]);
    uint32_t holds = 0;
    if (json_is(f[0], "union") && json_into(&f[1], '[')) while (json_more(&f[1], ']')) holds |= convex_holds(json_next(&f[1]));
    return holds ? holds : IS_ANY;
}

Json convex_inner(Json type, const char *key, size_t len) {
    static const char *const names[] = { "type", "value", "values" };
    Json f[3], none = { 0 };
    if (!json_fields(&type, names, f, 3)) return none;
    if (json_is(f[0], "array")) return key ? none : f[1];
    if (json_is(f[0], "record")) return key ? json_get(f[2], "fieldType") : none;
    if (json_is(f[0], "object") && key && json_into(&f[1], '{')) {
        while (json_more(&f[1], '}')) {
            Json name = json_next(&f[1]), about = json_next(&f[1]);
            if ((size_t)(name.end - name.p) == len + 2 && !memcmp(name.p + 1, key, len)) return json_get(about, "fieldType");
        }
        return none;
    }
    // Which of several shapes a value has is not known here. Only what a single one of them says is certain.
    Json found = none;
    if (json_is(f[0], "union") && json_into(&f[1], '[')) {
        while (json_more(&f[1], ']')) {
            Json one = convex_inner(json_next(&f[1]), key, len);
            if (one.p && found.p) return none;
            if (one.p) found = one;
        }
    }
    return found;
}

char *convex_link(Json type) {
    static const char *const names[] = { "type", "value", "tableName" };
    Json f[3];
    if (!json_fields(&type, names, f, 3)) return NULL;
    if (json_is(f[0], "id")) return json_string(f[2]);
    // A list of ids points at that table as well.
    if (json_is(f[0], "array")) return convex_link(f[1]);
    char *found = NULL;
    if (json_is(f[0], "union") && json_into(&f[1], '[')) {
        while (json_more(&f[1], ']')) {
            char *one = convex_link(json_next(&f[1]));
            if (one && found && strcmp(one, found)) { free(one); free(found); return NULL; }
            if (one && found) free(one); else if (one) found = one;
        }
    }
    return found;
}

// ---- towards people

void convex_plain(Buf *out, Json v, Json type) {
    Marked m = json_kind(v) == '{' ? marked(v) : (Marked){ 0 };
    if (m.kind == IS_WHOLE) {
        char text[48];
        snprintf(text, sizeof text, convex_holds(type) == IS_WHOLE ? "%lld" : "{\"$integer\":\"%lld\"}", (long long)(int64_t)eight(m.text));
        buf_say(out, text);
    } else if (json_kind(v) == '{' && !m.kind) {
        json_into(&v, '{');
        buf_say(out, "{");
        for (bool first = true; json_more(&v, '}'); first = false) {
            Json key = json_next(&v), value = json_next(&v);
            if (!value.p) break;
            if (!first) buf_say(out, ",");
            buf_add(out, key.p, (size_t)(key.end - key.p));
            buf_say(out, ":");
            // Without a type nothing further in has one either.
            convex_plain(out, value, type.p ? convex_inner(type, key.p + 1, (size_t)(key.end - key.p) - 2) : type);
        }
        buf_say(out, "}");
    } else if (json_kind(v) == '[') {
        Json of = type.p ? convex_inner(type, NULL, 0) : type;
        json_into(&v, '[');
        buf_say(out, "[");
        for (bool first = true; json_more(&v, ']'); first = false) {
            Json value = json_next(&v);
            if (!value.p) break;
            if (!first) buf_say(out, ",");
            convex_plain(out, value, of);
        }
        buf_say(out, "]");
    } else if (convex_kind(v) == IS_REAL && !m.kind) {
        char text[40];
        digits(text, sizeof text, real_of(v, m));
        buf_say(out, text);
    } else buf_add(out, v.p, (size_t)(v.end - v.p));
}

static bool as_kind(Buf *out, uint32_t kind, const char *p, size_t n, const Field *f, char *why, size_t room);

// Whether somebody who typed this text into the field would get something else than a text.
static bool looks_other(const char *p, size_t n, const Field *f) {
    static const uint32_t all[] = { IS_REAL, IS_WHOLE, IS_YES, IS_BYTES, IS_LIST, IS_OBJECT };
    uint32_t others = f->holds & ~(uint32_t)(IS_TEXT | IS_NULL);
    if (!others || !n) return false;
    if (n >= 2 && *p == '"' && p[n - 1] == '"') return true;
    if (n == 4 && !memcmp(p, "null", 4)) return true;
    // Most texts start with a letter that nothing else starts with.
    if (!strchr("0123456789-+.tTfFnNiIxX[{", *p)) return false;
    char why[200] = "";
    Buf out = { 0 };
    bool other = false;
    for (size_t i = 0; i < sizeof all / sizeof *all && !other; i++) if ((others & all[i]) && (all[i] != IS_YES || n > 1)) other = as_kind(&out, all[i], p, n, f, why, sizeof why) || *why;
    free(out.data);
    return other;
}

void convex_show(sqlite3_context *to, Json v, const Field *f) {
    Marked m = json_kind(v) == '{' ? marked(v) : (Marked){ 0 };
    size_t n;
    switch (m.kind ? m.kind : convex_kind(v)) {
        // Told apart from a null by whoever looks.
        case 0: sqlite3_result_null(to); sqlite3_result_subtype(to, LITE_ABSENT); return;
        case IS_NULL: sqlite3_result_null(to); return;
        case IS_WHOLE: sqlite3_result_int64(to, (int64_t)eight(m.text)); if (f->holds & IS_REAL) sqlite3_result_subtype(to, LITE_BIG); return;
        case IS_REAL: {
            double d = real_of(v, m);
            // SQLite has no such number and would make it a null.
            if (isnan(d)) sqlite3_result_text(to, "NaN", 3, SQLITE_STATIC); else sqlite3_result_double(to, d);
            return;
        }
        case IS_YES:
            if (!(f->holds & ~(uint32_t)(IS_YES | IS_NULL))) { sqlite3_result_int(to, *v.p == 't'); sqlite3_result_subtype(to, LITE_YES); }
            else sqlite3_result_text(to, *v.p == 't' ? "true" : "false", -1, SQLITE_STATIC);
            return;
        case IS_BYTES: {
            unsigned char *data = unpacked(m.text, &n);
            sqlite3_result_blob64(to, data ? data : (void *)"", n, data ? free : SQLITE_STATIC);
            return;
        }
        case IS_TEXT: {
            n = (size_t)(v.end - v.p) - 2;
            if (!memchr(v.p + 1, '\\', n)) {
                sqlite3_result_text64(to, v.p + 1, n, SQLITE_TRANSIENT, SQLITE_UTF8);
                if (looks_other(v.p + 1, n, f)) sqlite3_result_subtype(to, LITE_QUOTED);
                return;
            }
            Buf plain = { 0 };
            json_plain(&plain, v.p + 1, n);
            bool other = looks_other(plain.data ? plain.data : "", plain.len, f);
            sqlite3_result_text64(to, plain.data ? plain.data : "", plain.len, plain.data ? free : SQLITE_STATIC, SQLITE_UTF8);
            if (other) sqlite3_result_subtype(to, LITE_QUOTED);
            return;
        }
    }
    Buf out = { 0 };
    convex_plain(&out, v, f->type);
    sqlite3_result_text64(to, out.data, out.len, free, SQLITE_UTF8);
}

// The text that a value has on screen, so that a row is found again by what somebody saw.
// ---- words, as a search index of Convex sees them

static locale_t letters;
static pthread_once_t letters_once = PTHREAD_ONCE_INIT;
static void letters_find(void) {
    letters = newlocale(LC_CTYPE_MASK, "C.UTF-8", NULL);
    if (!letters) letters = newlocale(LC_CTYPE_MASK, "en_US.UTF-8", NULL);
}

// Reads one letter and moves on. What is no letter in UTF-8 parts two words.
static wint_t letter(const char **p, const char *end) {
    unsigned char a = (unsigned char)*(*p)++;
    if (a < 0x80) return a;
    int more = a >= 0xF0 ? 3 : a >= 0xE0 ? 2 : a >= 0xC0 ? 1 : 0;
    wint_t w = more == 3 ? a & 7 : more == 2 ? a & 15 : a & 31;
    if (!more || end - *p < more) return ' ';
    while (more--) w = w << 6 | ((unsigned char)*(*p)++ & 63);
    return w;
}

// The next word in small letters, or false at the end. Convex leaves words of 32 bytes and more out.
typedef struct { wint_t w[32]; uint32_t n; } Word;
static bool word(const char **p, const char *end, Word *out) {
    while (*p < end) {
        size_t bytes = 0;
        out->n = 0;
        while (*p < end) {
            const char *at = *p;
            wint_t w = letter(p, end);
            if (!(letters ? iswalnum_l(w, letters) : w > 127 || iswalnum(w))) break;
            bytes += (size_t)(*p - at);
            if (out->n < 32) out->w[out->n++] = letters ? towlower_l(w, letters) : w < 128 ? towlower(w) : w;
        }
        if (bytes && bytes < 32) return true;
    }
    return false;
}

// Any of the words is enough, and the last one may be the beginning of a word.
static bool finds(const char *text, size_t len, const char *words, size_t words_len) {
    pthread_once(&letters_once, letters_find);
    Word wanted[16], one;
    uint32_t n = 0;
    const char *p = words, *end = words + words_len;
    while (n < 16 && word(&p, end, &wanted[n])) n++;
    for (p = text, end = text + len; n && word(&p, end, &one);)
        for (uint32_t i = 0; i < n; i++)
            if ((one.n == wanted[i].n || (i == n - 1 && one.n > wanted[i].n)) && !memcmp(one.w, wanted[i].w, wanted[i].n * sizeof one.w[0])) return true;
    return false;
}

// `x match 0` asks whether a field is missing, and `x match 1` whether it is there. With a text it looks for words, for
// when the search index cannot do it, such as beside an `or`.
void convex_matches(sqlite3_context *to, int count, sqlite3_value **args) {
    if (sqlite3_value_type(args[0]) != SQLITE_INTEGER) {
        if (sqlite3_value_type(args[0]) == SQLITE_NULL) return;
        const char *words = (const char *)sqlite3_value_text(args[0]);
        const char *text = sqlite3_value_type(args[1]) == SQLITE_TEXT ? (const char *)sqlite3_value_text(args[1]) : NULL;
        sqlite3_result_int(to, text && words && finds(text, (size_t)sqlite3_value_bytes(args[1]), words, (size_t)sqlite3_value_bytes(args[0])));
        return;
    }
    // What shown() gives for a missing field is a text.
    int kind = sqlite3_value_type(args[1]);
    bool there = kind == SQLITE_TEXT ? strcmp((const char *)sqlite3_value_text(args[1]), convex_missing) != 0 : kind != SQLITE_NULL || sqlite3_value_subtype(args[1]) != LITE_ABSENT;
    sqlite3_result_int(to, there == (sqlite3_value_int(args[0]) != 0));
}

void convex_shown(sqlite3_context *to, int count, sqlite3_value **args) {
    sqlite3_value *v = args[0];
    unsigned mark = sqlite3_value_subtype(v);
    char text[40];
    switch (sqlite3_value_type(v)) {
        case SQLITE_NULL:
            if (mark == LITE_ABSENT) sqlite3_result_text(to, convex_missing, -1, SQLITE_STATIC); else sqlite3_result_null(to);
            return;
        case SQLITE_INTEGER: {
            long long n = sqlite3_value_int64(v);
            if (mark == LITE_YES) snprintf(text, sizeof text, n ? "true" : "false"); else snprintf(text, sizeof text, mark == LITE_BIG ? "%lldn" : "%lld", n);
            break;
        }
        case SQLITE_FLOAT: {
            double d = sqlite3_value_double(v);
            if (!isfinite(d)) snprintf(text, sizeof text, d < 0 ? "-Infinity" : "Infinity");
            else if (d == 0 && signbit(d)) snprintf(text, sizeof text, "-0.0");
            else digits(text, sizeof text, d);
            break;
        }
        case SQLITE_BLOB: {
            const void *data = sqlite3_value_blob(v);
            size_t n = (size_t)sqlite3_value_bytes(v);
            char *hex = sqlite3_malloc64(n * 2 + 4);
            if (!hex) { sqlite3_result_error_nomem(to); return; }
            memcpy(hex, "x'", 2);
            hex_of(hex + 2, data, n);
            hex[2 + n * 2] = '\'';
            sqlite3_result_text64(to, hex, n * 2 + 3, sqlite3_free, SQLITE_UTF8);
            return;
        }
        default: {
            const char *p = (const char *)sqlite3_value_text(v);
            size_t n = (size_t)sqlite3_value_bytes(v);
            if (mark != LITE_QUOTED) { sqlite3_result_text64(to, p, n, SQLITE_TRANSIENT, SQLITE_UTF8); return; }
            Buf out = { 0 };
            json_text(&out, p, n);
            sqlite3_result_text64(to, out.data, out.len, free, SQLITE_UTF8);
            return;
        }
    }
    sqlite3_result_text(to, text, -1, SQLITE_TRANSIENT);
}

void convex_scalar(Json v, uint32_t kind, const Field *f, uint8_t *rank, bool *exact, int64_t *whole, double *real, char **text, size_t *len) {
    Marked m = json_kind(v) == '{' ? marked(v) : (Marked){ 0 };
    Buf out = { 0 };
    *rank = 1;
    if (kind == IS_WHOLE) { *exact = true; *whole = (int64_t)eight(m.text); *real = (double)*whole; return; }
    if (kind == IS_REAL) {
        *real = real_of(v, m);
        if (!isnan(*real)) return;
        buf_say(&out, "NaN");
    } else if (kind == IS_YES) {
        if (!(f->holds & ~(uint32_t)(IS_YES | IS_NULL))) { *exact = true; *whole = *v.p == 't'; *real = (double)*whole; return; }
        buf_say(&out, *v.p == 't' ? "true" : "false");
    } else if (kind == IS_BYTES) {
        *rank = 3;
        *text = (char *)unpacked(m.text, len);
        return;
    } else convex_plain(&out, v, f->type);
    *rank = 2;
    *text = out.data;
    *len = out.len;
}

// ---- towards Convex

static const char *a_kind(uint32_t holds) {
    static const struct { uint32_t kind; const char *name; } all[] = { { IS_WHOLE, "a whole number" }, { IS_REAL, "a number" }, { IS_YES, "true or false" }, { IS_TEXT, "a text" }, { IS_BYTES, "bytes" },
        { IS_LIST, "a list such as [1, 2]" }, { IS_OBJECT, "an object such as {\"a\": 1}" }, { IS_NULL, "null" } };
    for (size_t i = 0; i < sizeof all / sizeof *all; i++) if ((holds & ~(uint32_t)IS_NULL) == all[i].kind || holds == all[i].kind) return all[i].name;
    return NULL;
}

// Written as 5, as 5n the way JavaScript does, or as {"$integer":"5"} the way it stands inside of a list.
static bool whole_text(const char *p, size_t n, int64_t *out) {
    static const char open[] = "{\"$integer\":\"";
    char text[32], *end;
    if (n > sizeof open + 1 && !memcmp(p, open, sizeof open - 1) && !memcmp(p + n - 2, "\"}", 2)) { p += sizeof open - 1; n -= sizeof open + 1; }
    else if (n > 1 && p[n - 1] == 'n') n--;
    if (!n || n >= sizeof text) return false;
    memcpy(text, p, n);
    text[n] = 0;
    if (!isdigit((unsigned char)text[n - 1]) || (!isdigit((unsigned char)*text) && *text != '-' && *text != '+')) return false;
    errno = 0;
    *out = strtoll(text, &end, 10);
    return !errno && !*end;
}

static bool real_text(const char *p, size_t n, double *out) {
    char text[400], *end;
    if (!n || n >= sizeof text) return false;
    memcpy(text, p, n);
    text[n] = 0;
    bool minus = *text == '-';
    const char *word = text + (minus || *text == '+');
    if (!strcasecmp(word, "nan")) { *out = NAN; return true; }
    if (!strcasecmp(word, "infinity") || !strcasecmp(word, "inf")) { *out = minus ? -INFINITY : INFINITY; return true; }
    // No spaces, and none of the forms with letters that only C knows.
    if (text[strspn(text, "+-0123456789.eE")]) return false;
    *out = strtod(text, &end);
    return end != text && !*end && isfinite(*out);
}

static bool hex_text(const char *p, size_t n, Buf *out) {
    size_t from;
    if (n >= 3 && (*p == 'x' || *p == 'X') && p[1] == '\'' && p[n - 1] == '\'') { from = 2; n--; }
    else if (n >= 2 && ((*p == '0' && (p[1] == 'x' || p[1] == 'X')) || (*p == '\\' && p[1] == 'x'))) from = 2;
    else return false;
    if ((n - from) % 2) return false;
    for (; from < n; from += 2) {
        if (!isxdigit((unsigned char)p[from]) || !isxdigit((unsigned char)p[from + 1])) return false;
        char two[3] = { p[from], p[from + 1], 0 }, byte = (char)strtol(two, NULL, 16);
        buf_add(out, &byte, 1);
    }
    return true;
}

static void quoted(Buf *out, const char *p, size_t n) { json_text(out, p, n); }

// Rewrites JSON of a person as Convex takes it.
static bool nested(Buf *out, Json v, Json type, char *why, size_t room) {
    uint32_t holds = type.p ? convex_holds(type) : IS_ANY;
    char first = json_kind(v);
    if (first == '{') {
        Marked m = marked(v);
        int64_t whole;
        // Digits of a person, or the bytes of Convex itself.
        if (m.kind == IS_WHOLE && whole_text(m.text.p + 1, (size_t)(m.text.end - m.text.p) - 2, &whole)) { convex_whole(out, whole); return true; }
        if (m.kind) {
            size_t n;
            unsigned char *b = unpacked(m.text, &n);
            bool good = b && (m.kind == IS_BYTES || n == 8);
            free(b);
            if (!good) { snprintf(why, room, "%s has to be written in base64.", m.kind == IS_BYTES ? "$bytes" : m.kind == IS_WHOLE ? "$integer" : "$float"); return false; }
            buf_add(out, v.p, (size_t)(v.end - v.p));
            return true;
        }
        json_into(&v, '{');
        buf_say(out, "{");
        for (bool start = true; json_more(&v, '}'); start = false) {
            Json key = json_next(&v), value = json_next(&v);
            if (!value.p) break;
            if (!start) buf_say(out, ",");
            buf_add(out, key.p, (size_t)(key.end - key.p));
            buf_say(out, ":");
            if (!nested(out, value, type.p ? convex_inner(type, key.p + 1, (size_t)(key.end - key.p) - 2) : type, why, room)) return false;
        }
        buf_say(out, "}");
        return true;
    }
    if (first == '[') {
        Json of = type.p ? convex_inner(type, NULL, 0) : type;
        json_into(&v, '[');
        buf_say(out, "[");
        for (bool start = true; json_more(&v, ']'); start = false) {
            Json value = json_next(&v);
            if (!value.p) break;
            if (!start) buf_say(out, ",");
            if (!nested(out, value, of, why, room)) return false;
        }
        buf_say(out, "]");
        return true;
    }
    if (convex_kind(v) == IS_REAL && (holds & (IS_WHOLE | IS_REAL)) == IS_WHOLE) {
        int64_t whole;
        if (!whole_text(v.p, (size_t)(v.end - v.p), &whole)) { snprintf(why, room, "%.*s is not a whole number that fits into 64 bits.", (int)(v.end - v.p < 40 ? v.end - v.p : 40), v.p); return false; }
        convex_whole(out, whole);
        return true;
    }
    if (convex_kind(v) == IS_REAL) { convex_real(out, real_of(v, (Marked){ 0 })); return true; }
    buf_add(out, v.p, (size_t)(v.end - v.p));
    return true;
}

// A typed text for one kind of value. False when it is none of that kind.
static bool as_kind(Buf *out, uint32_t kind, const char *p, size_t n, const Field *f, char *why, size_t room) {
    int64_t whole;
    double real;
    Buf bytes = { 0 };
    switch (kind) {
        case IS_WHOLE: if (!whole_text(p, n, &whole)) return false; convex_whole(out, whole); return true;
        case IS_REAL: if (!real_text(p, n, &real)) return false; convex_real(out, real); return true;
        case IS_YES: {
            bool yes = (n == 4 && !strncasecmp(p, "true", 4)) || (n == 1 && *p == '1'), no = (n == 5 && !strncasecmp(p, "false", 5)) || (n == 1 && *p == '0');
            if (yes || no) buf_say(out, yes ? "true" : "false");
            return yes || no;
        }
        case IS_BYTES: {
            bool good = hex_text(p, n, &bytes);
            if (good) convex_bytes(out, (unsigned char *)bytes.data, bytes.len);
            free(bytes.data);
            return good;
        }
        case IS_LIST: case IS_OBJECT: {
            Json v = { p, p + n };
            json_skip(&v);
            if (json_kind(v) != (kind == IS_LIST ? '[' : '{') || !is_json(p, n)) return false;
            Json one = json_next(&v);
            return one.p && convex_kind(one) == kind && nested(out, one, f->type, why, room);
        }
    }
    return false;
}

bool convex_take(Buf *out, sqlite3_value *v, const Field *f, Json old, char *why, size_t room) {
    *why = 0;
    uint32_t holds = f->holds, was = convex_kind(old);
    // A field that nothing is known about yet takes everything.
    if (!holds || !(holds & ~(uint32_t)IS_NULL)) holds = f->type.p && holds ? holds : IS_ANY;
    int type = sqlite3_value_type(v);
    if (type == SQLITE_NULL) { buf_say(out, "null"); return true; }
    if (type == SQLITE_INTEGER || type == SQLITE_FLOAT) {
        int64_t whole = sqlite3_value_int64(v);
        double real = sqlite3_value_double(v);
        if (sqlite3_value_subtype(v) == LITE_BIG && (holds & IS_WHOLE)) { convex_whole(out, whole); return true; }
        if (type == SQLITE_INTEGER && (holds & (IS_YES | IS_REAL | IS_WHOLE)) == IS_YES && (whole == 0 || whole == 1)) { buf_say(out, whole ? "true" : "false"); return true; }
        // Numbers are what JavaScript makes of digits, so an int64 is only one where the field has them.
        bool exact = type == SQLITE_INTEGER || (real >= -9223372036854775808.0 && real < 9223372036854775808.0 && real == (double)(int64_t)real);
        if ((holds & IS_WHOLE) && exact && (!(holds & IS_REAL) || (type == SQLITE_INTEGER && was == IS_WHOLE))) { convex_whole(out, whole); return true; }
        if (holds & IS_REAL) {
            // JavaScript would round such a number, and nobody would see it.
            if (type == SQLITE_INTEGER && (whole == INT64_MIN || llabs(whole) > 1LL << 53) && (int64_t)(real >= 9223372036854775807.0 ? 0 : real) != whole) {
                snprintf(why, room, holds & IS_WHOLE ? "A number of Convex would round %lld. Write int64(%lld) to keep every digit." : "A number of Convex would round %lld. An int64 or a string does not.", (long long)whole, (long long)whole);
                return false;
            }
            convex_real(out, real);
            return true;
        }
        if (!(holds & IS_TEXT)) { const char *is = a_kind(holds); snprintf(why, room, "\"%s\" holds %s, and this is a number.", f->name, is ? is : "other kinds of values"); return false; }
    }
    if (type == SQLITE_BLOB && (holds & IS_BYTES)) { convex_bytes(out, sqlite3_value_blob(v), (size_t)sqlite3_value_bytes(v)); return true; }
    const char *p = (const char *)sqlite3_value_text(v);
    size_t n = (size_t)sqlite3_value_bytes(v);
    if (!p) p = "";
    uint32_t real_kinds = holds & ~(uint32_t)IS_NULL;
    // What json() gives is a value that says itself what it is, such as json('"5"') for a text and json('null') for a null.
    if (sqlite3_value_subtype(v) == LITE_JSON) {
        if ((holds & IS_NULL) && n == 4 && !memcmp(p, "null", 4)) { buf_say(out, "null"); return true; }
        Field as = *f;
        as.holds = holds;
        return convex_read(out, p, n, 1, &as, why, room);
    }
    if (real_kinds == IS_TEXT) { quoted(out, p, n); return true; }
    size_t from = out->len;
    // What somebody types into a cell reads the way cells are written, so 5 is a number there and "5" a text. In SQL '5' is a text already, and json() says that it is none.
    bool typed = sqlite3_value_frombind(v), said = sqlite3_value_subtype(v) == LITE_JSON;
    uint32_t number = typed || said || !(real_kinds & IS_TEXT) || !strcasecmp(p, "nan") ? 0 : (uint32_t)(IS_REAL | IS_WHOLE | IS_BYTES);
    if (n && *p == '{') number &= ~(uint32_t)IS_WHOLE;
    static const uint32_t order[] = { IS_REAL, IS_WHOLE, IS_YES, IS_BYTES, IS_LIST, IS_OBJECT };
    for (size_t i = 0; i < sizeof order / sizeof *order; i++) {
        // `1` is only a yes where nothing else can be meant.
        bool only = !(real_kinds & (IS_TEXT | IS_REAL | IS_WHOLE)) || order[i] != IS_YES || n > 1;
        if ((real_kinds & order[i] & ~number) && only && as_kind(out, order[i], p, n, f, why, room)) return true;
        if (*why) return false;
        out->len = from;
    }
    if (real_kinds & IS_TEXT) {
        // Quotes say that a text is meant, such as "5" where a number would be as good.
        if (n >= 2 && *p == '"' && p[n - 1] == '"' && is_json(p, n)) buf_add(out, p, n); else quoted(out, p, n);
        return true;
    }
    const char *is = a_kind(holds);
    snprintf(why, room, "\"%s\" holds %s, and \"%.*s\" is not that.", f->name, is ? is : "other kinds of values", (int)(n < 60 ? n : 60), p);
    return false;
}

// ---- values of a file

static bool code_like(const char *p, size_t n) { size_t at = n && *p == '-'; return n > at + 1 && p[at] == '0' && isdigit((unsigned char)p[at + 1]); }

bool convex_read(Buf *out, const char *p, size_t n, int from, const Field *f, char *why, size_t room) {
    *why = 0;
    uint32_t kinds = f->holds & ~(uint32_t)IS_NULL;
    if (!kinds) kinds = IS_ANY & ~(uint32_t)IS_NULL;
    size_t start = out->len;
    if (from == 1) {
        Json v = { p, p + n };
        uint32_t kind = convex_kind(v);
        if (kind == IS_REAL && !(kinds & IS_REAL) && (kinds & IS_WHOLE)) kind = IS_WHOLE;
        if (kind == IS_WHOLE && *p != '{') { if (as_kind(out, IS_WHOLE, p, n, f, why, room)) return true; }
        else if (kinds & kind) return nested(out, v, f->type, why, room);
        out->len = start;
        if (*why) return false;
    } else if (from == 2 && (kinds & IS_TEXT)) { json_text(out, p, n); return true; }
    static const uint32_t order[] = { IS_REAL, IS_WHOLE, IS_YES, IS_BYTES, IS_LIST, IS_OBJECT };
    int64_t whole;
    for (size_t i = 0; from != 1 && i < sizeof order / sizeof *order; i++) {
        uint32_t kind = order[i];
        if (!(kinds & kind)) continue;
        if (kinds & IS_TEXT) {
            // Where a text would do as well, 007 is a code, 1 is a number and nothing but true and false is one of those.
            if ((kind & (IS_REAL | IS_WHOLE)) && (code_like(p, n) || !plain_number(p, n))) continue;
            if (kind == IS_YES && n < 4) continue;
        }
        // A number that JavaScript would round keeps its digits as an int64.
        if (kind == IS_REAL && (kinds & IS_WHOLE) && n > 15 && whole_text(p, n, &whole) && (whole > 9007199254740992 || whole < -9007199254740992)) continue;
        if (as_kind(out, kind, p, n, f, why, room)) return true;
        if (*why) return false;
        out->len = start;
    }
    if ((kinds & IS_TEXT) && (from != 1 || kinds == IS_TEXT)) { json_text(out, p, n); return true; }
    const char *is = a_kind(f->holds);
    snprintf(why, room, "This is not %s.", is ? is : "a value of the kinds that this field holds");
    return false;
}

// A number of JSON. What is written just now has nothing behind it yet that would end it.
static double number_of(Json v) {
    char text[400];
    size_t n = (size_t)(v.end - v.p);
    if (n >= sizeof text) n = sizeof text - 1;
    memcpy(text, v.p, n);
    text[n] = 0;
    return strtod(text, NULL);
}

// Two literals. Numbers are the same when they mean the same, however they are written.
static bool alike(Json a, Json b) {
    if (convex_kind(a) != convex_kind(b)) return false;
    if (json_kind(a) == '"') {
        char *x = json_string(a), *y = json_string(b);
        bool same = !strcmp(x, y);
        free(x);
        free(y);
        return same;
    }
    if (convex_kind(a) == IS_REAL && *a.p != '{' && *b.p != '{') return number_of(a) == number_of(b);
    return a.end - a.p == b.end - b.p && !memcmp(a.p, b.p, (size_t)(a.end - a.p));
}

bool convex_allows(Json v, Json type, const Ids *ids) {
    static const char *const names[] = { "type", "value", "keys", "values", "tableName" };
    static const struct { const char *name; uint32_t kind; } plain[] = { { "null", IS_NULL }, { "number", IS_REAL }, { "bigint", IS_WHOLE }, { "boolean", IS_YES }, { "string", IS_TEXT }, { "id", IS_TEXT }, { "bytes", IS_BYTES } };
    Json f[5];
    uint32_t kind = convex_kind(v);
    // What is not understood is left to Convex.
    if (!json_fields(&type, names, f, 5)) return true;
    if (json_is(f[0], "id") && kind == IS_TEXT && ids) {
        char *id = json_string(v), *table = json_string(f[4]);
        bool fits = !table || ids->fits(ids->who, id, table);
        free(id);
        free(table);
        return fits;
    }
    for (size_t i = 0; i < sizeof plain / sizeof *plain; i++) if (json_is(f[0], plain[i].name)) return kind == plain[i].kind;
    if (json_is(f[0], "literal")) return alike(v, f[1]);
    if (json_is(f[0], "union")) {
        if (!json_into(&f[1], '[')) return true;
        while (json_more(&f[1], ']')) if (convex_allows(v, json_next(&f[1]), ids)) return true;
        return false;
    }
    if (json_is(f[0], "array")) {
        if (kind != IS_LIST) return false;
        json_into(&v, '[');
        while (json_more(&v, ']')) { Json one = json_next(&v); if (!one.p || !convex_allows(one, f[1], ids)) return false; }
        return true;
    }
    if (json_is(f[0], "record")) {
        if (kind != IS_OBJECT) return false;
        Json of = json_get(f[3], "fieldType");
        json_into(&v, '{');
        while (json_more(&v, '}')) { Json key = json_next(&v), one = json_next(&v); if (!one.p || !convex_allows(key, f[2], ids) || !convex_allows(one, of, ids)) return false; }
        return true;
    }
    if (json_is(f[0], "object")) {
        if (kind != IS_OBJECT) return false;
        Json fields = f[1], all = v;
        json_into(&all, '{');
        while (json_more(&all, '}')) {
            Json key = json_next(&all), one = json_next(&all), known = { 0 }, look = fields;
            if (!one.p || !json_into(&look, '{')) return !one.p ? false : true;
            while (json_more(&look, '}')) { Json name = json_next(&look), about = json_next(&look); if (alike(name, key)) known = json_get(about, "fieldType"); }
            if (!known.p || !convex_allows(one, known, ids)) return false;
        }
        if (!json_into(&fields, '{')) return true;
        while (json_more(&fields, '}')) {
            Json name = json_next(&fields), about = json_next(&fields), has = v;
            if (json_kind(json_get(about, "optional")) == 't') continue;
            bool there = false;
            json_into(&has, '{');
            while (!there && json_more(&has, '}')) { there = alike(json_next(&has), name); json_next(&has); }
            if (!there) return false;
        }
        return true;
    }
    return true;
}
