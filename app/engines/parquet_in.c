// Reads Parquet files. One group of rows after another is unpacked column by column and handed on as rows.
// It knows plain columns, columns inside of a struct, and lists of plain values.
#include "read.h"
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

enum { P_BOOL, P_INT32, P_INT64, P_INT96, P_FLOAT, P_DOUBLE, P_BYTES, P_FIXED };
enum { AS_PLAIN, AS_TEXT, AS_JSON, AS_DATE, AS_TIME, AS_STAMP, AS_MOMENT, AS_DECIMAL, AS_COUNT, AS_UUID, AS_HALF, AS_LOST };
enum { DEEP = 60 };

// ---- the language the file describes itself in

typedef struct { const uint8_t *p, *end; bool bad; } In;

static uint64_t vary(In *in) {
    uint64_t v = 0;
    for (int shift = 0; shift < 64; shift += 7) { if (in->p >= in->end) break; uint8_t b = *in->p++; v |= (uint64_t)(b & 127) << shift; if (b < 128) return v; }
    in->bad = true;
    return 0;
}
static int64_t zigzag(In *in) { uint64_t v = vary(in); return (int64_t)(v >> 1) ^ -(int64_t)(v & 1); }
static int byte(In *in) { if (in->p >= in->end) { in->bad = true; return 0; } return *in->p++; }

// The next field of a struct as its type, or 0 at the end.
static int field(In *in, int *id) {
    int b = byte(in);
    if (in->bad || (b & 15) == 0) return 0;
    *id = b >> 4 ? *id + (b >> 4) : (int)zigzag(in);
    return b & 15;
}
static uint64_t list(In *in, int *type) {
    int b = byte(in);
    *type = b & 15;
    uint64_t n = b >> 4 == 15 ? vary(in) : (uint64_t)(b >> 4);
    if (n > (uint64_t)(in->end - in->p)) { in->bad = true; return 0; }
    return n;
}
static void skip(In *in, int type, int deep);
// In a list or a map a yes or no takes a byte, while in a struct it is part of the type.
static void skip_item(In *in, int type, int deep) { if (type == 1 || type == 2) byte(in); else skip(in, type, deep); }
static void skip(In *in, int type, int deep) {
    if (deep > DEEP) in->bad = true;
    if (in->bad) return;
    int id = 0, t;
    switch (type) {
        case 1: case 2: break;
        case 3: byte(in); break;
        case 4: case 5: case 6: vary(in); break;
        case 7: if (in->end - in->p < 8) in->bad = true; else in->p += 8; break;
        case 8: { uint64_t n = vary(in); if (n > (uint64_t)(in->end - in->p)) in->bad = true; else in->p += n; break; }
        case 9: case 10: { uint64_t n = list(in, &t); while (n-- && !in->bad) skip_item(in, t, deep + 1); break; }
        case 11: { uint64_t n = vary(in); if (!n) break; int kv = byte(in); if (n > (uint64_t)(in->end - in->p)) in->bad = true; while (n-- && !in->bad) { skip_item(in, kv >> 4, deep + 1); skip_item(in, kv & 15, deep + 1); } break; }
        case 12: while ((t = field(in, &id))) skip(in, t, deep + 1); break;
        default: in->bad = true;
    }
}
static char *said(In *in) {
    uint64_t n = vary(in);
    if (n > (uint64_t)(in->end - in->p)) { in->bad = true; n = 0; }
    char *out = strndup((const char *)in->p, n);
    if (!out) abort();
    in->p += n;
    return out;
}

// ---- what is in the file

typedef struct {
    char *name;
    int type, as, width, scale, digits;
    // Millionths, thousandths or billionths of a second.
    int unit;
    // How deep it is defined and how often repeated, and the depth from which there is a list and a value in it.
    int most_def, most_rep, list_def;
    bool unread;
} Leaf;

typedef struct { int codec; uint64_t values, at, dict, size; } Chunk;
typedef struct { uint64_t rows; Chunk *chunks; } Group;

// The values of one column in a group. `ends[i]` is where the text of row i ends.
typedef struct { Buf text; uint64_t *ends; uint8_t *there; uint64_t rows, room; } Filled;

typedef struct {
    Source *s;
    const uint8_t *map;
    size_t size;
    Leaf *leaves;
    size_t count;
    Group *groups;
    size_t many;
    uint64_t rows;
} File;

typedef struct { char *name; int type, width, repeat, children, old, scale, digits; int as, unit; bool utc, list, map; } Element;

static void element_read(In *in, Element *e) {
    *e = (Element){ .type = -1, .old = -1, .unit = 6 };
    int id = 0, t;
    while ((t = field(in, &id)) && !in->bad) {
        if (id == 1) e->type = (int)zigzag(in);
        else if (id == 2) e->width = (int)zigzag(in);
        else if (id == 3) e->repeat = (int)zigzag(in);
        else if (id == 4 && t == 8) { free(e->name); e->name = said(in); }
        else if (id == 5) e->children = (int)zigzag(in);
        else if (id == 6) e->old = (int)zigzag(in);
        else if (id == 7) e->scale = (int)zigzag(in);
        else if (id == 8) e->digits = (int)zigzag(in);
        else if (id == 10 && t == 12) {
            // The newer way to say what a column means.
            int what = 0, u;
            while ((u = field(in, &what)) && !in->bad) {
                int inner = 0, w;
                switch (what) {
                    case 1: case 4: e->as = AS_TEXT; skip(in, u, 0); break;
                    case 2: e->map = true; skip(in, u, 0); break;
                    case 3: e->list = true; skip(in, u, 0); break;
                    case 12: e->as = AS_JSON; skip(in, u, 0); break;
                    case 6: e->as = AS_DATE; skip(in, u, 0); break;
                    case 14: e->as = AS_UUID; skip(in, u, 0); break;
                    case 15: e->as = AS_HALF; skip(in, u, 0); break;
                    case 5: e->as = AS_DECIMAL; while ((w = field(in, &inner)) && !in->bad) { if (inner == 1) e->scale = (int)zigzag(in); else if (inner == 2) e->digits = (int)zigzag(in); else skip(in, w, 0); } break;
                    case 7: case 8:
                        e->as = what == 7 ? AS_TIME : AS_STAMP;
                        while ((w = field(in, &inner)) && !in->bad) {
                            if (inner == 1) e->utc = w == 1;
                            else if (inner == 2) { int k = 0, x; while ((x = field(in, &k)) && !in->bad) { e->unit = k == 1 ? 3 : k == 2 ? 6 : 9; skip(in, x, 0); } }
                            else skip(in, w, 0);
                        }
                        if (what == 8 && e->utc) e->as = AS_MOMENT;
                        break;
                    case 10: { int plain = 1; while ((w = field(in, &inner)) && !in->bad) { if (inner == 2) plain = w == 1; else skip(in, w, 0); } if (!plain) e->as = AS_COUNT; break; }
                    default: skip(in, u, 0);
                }
            }
        } else skip(in, t, 0);
    }
    e->map |= e->old == 1 || e->old == 2;
    e->list |= e->old == 3;
    if (!e->as) switch (e->old) {
        case 0: case 4: e->as = AS_TEXT; break;
        case 5: e->as = AS_DECIMAL; break;
        case 6: e->as = AS_DATE; break;
        case 7: case 8: e->as = AS_TIME; e->unit = e->old == 7 ? 3 : 6; break;
        case 9: case 10: e->as = AS_MOMENT; e->unit = e->old == 9 ? 3 : 6; break;
        case 11: case 12: case 13: case 14: e->as = AS_COUNT; break;
        case 19: e->as = AS_JSON; break;
        default: break;
    }
    if (!e->name) e->name = copy_text("");
    // The largest decimal there is has 76 digits, and what writes one down has room for no more.
    if (e->scale < 0 || e->scale > 76 || e->width < 0 || e->width > 1 << 24) in->bad = true;
}

// Walks one part of the tree and keeps the columns at its ends. A list has levels that only say that it is one, and
// `unnamed` is how many of them are still to come.
static void branch(File *f, In *in, uint64_t *left, const char *path, int def, int rep, int list_def, int deep, int unnamed) {
    if (*left == 0 || in->bad || deep > DEEP) { in->bad = true; return; }
    (*left)--;
    Element e;
    element_read(in, &e);
    if (deep > 0) {
        if (e.repeat != 0) def++;
        if (e.repeat == 2) { rep++; list_def = def; }
    }
    size_t n = strlen(path) + strlen(e.name) + 2;
    char *name = malloc(n);
    if (!name) abort();
    if (deep == 0) *name = 0;
    else if (unnamed) memcpy(name, path, strlen(path) + 1);
    else snprintf(name, n, "%s%s%s", path, *path ? "." : "", e.name);
    // Older files leave out the level of the values, and then the repeated one has the names of a struct below it.
    int below = e.repeat != 2 && e.list ? 2 : e.repeat != 2 && e.map ? 1 : unnamed == 2 && e.children == 1 ? 1 : 0;
    if (e.children > 0) for (int i = 0; i < e.children && !in->bad; i++) branch(f, in, left, name, def, rep, list_def, deep + 1, below);
    else if (deep > 0) {
        f->leaves = realloc(f->leaves, (f->count + 1) * sizeof *f->leaves);
        if (!f->leaves) abort();
        f->leaves[f->count++] = (Leaf){ copy_text(name), e.type, e.as, e.width, e.scale, e.digits, e.unit, def, rep, list_def, rep > 1 };
    }
    free(name);
    free(e.name);
}

static bool about(File *f, In *in) {
    int id = 0, t, kind;
    while ((t = field(in, &id)) && !in->bad) {
        // The columns come once, and before the groups that count on them.
        if (id == 2 && t == 9 && !f->count && !f->groups) {
            uint64_t left = list(in, &kind);
            branch(f, in, &left, "", 0, 0, 0, 0, 0);
        } else if (id == 3) f->rows = (uint64_t)zigzag(in);
        else if (id == 2) in->bad = true;
        else if (id == 4 && t == 9 && !f->groups) {
            uint64_t n = list(in, &kind);
            f->groups = calloc(n + 1, sizeof *f->groups);
            if (!f->groups) abort();
            for (uint64_t g = 0; g < n && !in->bad; g++) {
                Group *one = &f->groups[f->many++];
                one->chunks = calloc(f->count + 1, sizeof *one->chunks);
                if (!one->chunks) abort();
                int a = 0, u;
                while ((u = field(in, &a)) && !in->bad) {
                    if (a == 3) one->rows = (uint64_t)zigzag(in);
                    else if (a == 1 && u == 9) {
                        uint64_t many = list(in, &kind);
                        for (uint64_t c = 0; c < many && !in->bad; c++) {
                            Chunk chunk = { 0 };
                            int b = 0, w;
                            while ((w = field(in, &b)) && !in->bad) {
                                if (b != 3 || w != 12) { skip(in, w, 0); continue; }
                                int k = 0, x;
                                while ((x = field(in, &k)) && !in->bad) {
                                    if (k == 4) chunk.codec = (int)zigzag(in);
                                    else if (k == 5) chunk.values = (uint64_t)zigzag(in);
                                    else if (k == 7) chunk.size = (uint64_t)zigzag(in);
                                    else if (k == 9) chunk.at = (uint64_t)zigzag(in);
                                    else if (k == 11) chunk.dict = (uint64_t)zigzag(in);
                                    else skip(in, x, 0);
                                }
                            }
                            if (c < f->count) one->chunks[c] = chunk;
                        }
                    } else skip(in, u, 0);
                }
            }
        } else if (id == 4) in->bad = true;
        else skip(in, t, 0);
    }
    return !in->bad && f->count > 0;
}

// ---- the values of a page

// Small numbers, packed together or said once with how often they come.
static bool runs(const uint8_t **at, const uint8_t *end, int width, uint32_t *out, size_t n) {
    In in = { *at, end, false };
    size_t i = 0;
    if (width == 0) { memset(out, 0, n * sizeof *out); return true; }
    if (width > 32) return false;
    while (i < n) {
        uint64_t head = vary(&in);
        if (in.bad) return false;
        if (head & 1) {
            uint64_t groups = head >> 1, bytes = groups * (uint64_t)width;
            if (groups > 1ull << 40) return false;
            if (bytes > (uint64_t)(in.end - in.p)) bytes = (uint64_t)(in.end - in.p);
            uint64_t bits = 0;
            int have = 0;
            const uint8_t *p = in.p, *stop = in.p + bytes;
            for (uint64_t k = 0; k < groups * 8 && i < n; k++) {
                while (have < width) { bits |= (uint64_t)(p < stop ? *p : 0) << have; if (p < stop) p++; have += 8; }
                out[i++] = (uint32_t)(bits & ((1ull << width) - 1));
                bits >>= width;
                have -= width;
            }
            in.p = stop;
        } else {
            uint32_t v = 0;
            for (int b = 0; b < (width + 7) / 8; b++) v |= (uint32_t)byte(&in) << (8 * b);
            if (in.bad) return false;
            for (uint64_t k = head >> 1; k-- && i < n;) out[i++] = v;
        }
    }
    *at = in.p;
    return true;
}

// Numbers as steps from one to the next.
static bool steps(const uint8_t **at, const uint8_t *end, int64_t **out, uint64_t *n, uint64_t most) {
    In in = { *at, end, false };
    uint64_t block = vary(&in), minis = vary(&in);
    *n = vary(&in);
    int64_t value = zigzag(&in);
    if (in.bad || minis == 0 || minis > 512 || block == 0 || block % 128 || block > 1 << 20 || block / minis % 32 || *n > most) return false;
    *out = malloc((*n + 1) * sizeof **out);
    if (!*out) abort();
    uint64_t each = block / minis, i = 0;
    if (*n) (*out)[i++] = value;
    while (i < *n) {
        int64_t least = zigzag(&in);
        const uint8_t *widths = in.p;
        if (in.bad || (uint64_t)(in.end - in.p) < minis) return false;
        in.p += minis;
        for (uint64_t m = 0; m < minis && i < *n; m++) {
            int width = widths[m];
            if (width > 64 || (uint64_t)(in.end - in.p) < each / 8 * (uint64_t)width) return false;
            const uint8_t *p = in.p;
            unsigned __int128 bits = 0;
            int have = 0;
            for (uint64_t k = 0; k < each && i < *n; k++) {
                while (have < width) { bits |= (unsigned __int128)*p++ << have; have += 8; }
                uint64_t v = width == 64 ? (uint64_t)bits : (uint64_t)bits & ((1ull << width) - 1);
                bits >>= width;
                have -= width;
                value = (int64_t)((uint64_t)value + (uint64_t)least + v);
                (*out)[i++] = value;
            }
            in.p += each / 8 * (uint64_t)width;
        }
    }
    *at = in.p;
    return true;
}

static void day_text(Buf *o, int64_t days) {
    char out[40];
    int64_t z = days + 719468, era = (z >= 0 ? z : z - 146096) / 146097, doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    int d = (int)(doy - (153 * mp + 2) / 5 + 1), m = (int)(mp < 10 ? mp + 3 : mp - 9);
    long long y = yoe + era * 400 + (m <= 2);
    snprintf(out, sizeof out, "%04lld-%02d-%02d", y, m, d);
    buf_say(o, out);
}

static void time_text(Buf *o, int64_t part, int unit) {
    char out[60];
    int64_t one = unit == 3 ? 1000 : unit == 6 ? 1000000 : 1000000000, s = part / one, f = part % one;
    int n = snprintf(out, sizeof out, "%02d:%02d:%02d", (int)(s / 3600), (int)(s / 60 % 60), (int)(s % 60));
    if (f) {
        n += snprintf(out + n, sizeof out - (size_t)n, ".%0*lld", unit, (long long)f);
        // Thousandths, millionths or billionths, whichever says it all.
        while (!memcmp(out + n - 3, "000", 3)) n -= 3;
    }
    buf_add(o, out, (size_t)n);
}

static void whole_text(Buf *o, unsigned __int128 v, bool less, int scale) {
    char out[80];
    int n = sizeof out, digits = 0;
    do { if (digits == scale && scale > 0) out[--n] = '.'; out[--n] = (char)('0' + (int)(v % 10)); v /= 10; digits++; } while (v || digits <= scale);
    if (less) out[--n] = '-';
    buf_add(o, out + n, sizeof out - (size_t)n);
}

// Writes a value of a column down. Reals get as many digits as it takes to read the same number again.
static void value_text(Buf *o, const Leaf *l, const uint8_t *p, size_t n) {
    int64_t v = 0;
    char out[48];
    switch (l->type) {
        case P_BOOL: buf_say(o, *p ? "true" : "false"); return;
        case P_INT32: { int32_t x; memcpy(&x, p, 4); v = l->as == AS_COUNT ? (int64_t)(uint32_t)x : x; break; }
        case P_INT64: memcpy(&v, p, 8); break;
        case P_INT96: {
            int64_t part;
            int32_t day;
            memcpy(&part, p, 8);
            memcpy(&day, p + 8, 4);
            day_text(o, (int64_t)day - 2440588);
            buf_say(o, " ");
            time_text(o, part, 9);
            return;
        }
        case P_FLOAT: {
            float x;
            memcpy(&x, p, 4);
            for (int d = 6; d <= 9; d++) { snprintf(out, sizeof out, "%.*g", d, x); if (strtof(out, NULL) == x) break; }
            buf_say(o, isnan(x) ? "NaN" : isinf(x) ? x < 0 ? "-Infinity" : "Infinity" : out);
            return;
        }
        case P_DOUBLE: {
            double x;
            memcpy(&x, p, 8);
            for (int d = 15; d <= 17; d++) { snprintf(out, sizeof out, "%.*g", d, x); if (strtod(out, NULL) == x) break; }
            buf_say(o, isnan(x) ? "NaN" : isinf(x) ? x < 0 ? "-Infinity" : "Infinity" : out);
            return;
        }
        default:
            if (l->as == AS_DECIMAL && n <= 32) {
                // The largest byte comes first. Beyond 128 bits nothing is lost, it just cannot be shown.
                if (n > 16) { for (size_t i = 0; i + 16 < n; i++) if (p[i] != (p[0] & 128 ? 255 : 0)) { buf_say(o, "NaN"); return; } p += n - 16; n = 16; }
                unsigned __int128 x = n && p[0] & 128 ? ~(unsigned __int128)0 : 0;
                for (size_t i = 0; i < n; i++) x = x << 8 | p[i];
                bool less = n && p[0] & 128;
                whole_text(o, less ? -x : x, less, l->scale);
                return;
            }
            if (l->as == AS_UUID && n == 16) { for (int i = 0; i < 16; i++) { snprintf(out, sizeof out, "%s%02x", i == 4 || i == 6 || i == 8 || i == 10 ? "-" : "", p[i]); buf_say(o, out); } return; }
            if (l->as == AS_TEXT || l->as == AS_JSON) { buf_add(o, p, n); return; }
            static const char hex[] = "0123456789abcdef";
            buf_say(o, "\\x");
            buf_room(o, n * 2);
            for (size_t i = 0; i < n; i++) { o->data[o->len++] = hex[p[i] >> 4]; o->data[o->len++] = hex[p[i] & 15]; }
            return;
    }
    if (l->as == AS_DATE) day_text(o, v);
    else if (l->as == AS_TIME) time_text(o, v, l->unit);
    else if (l->as == AS_STAMP || l->as == AS_MOMENT) {
        int64_t day = (l->unit == 3 ? 1000 : l->unit == 6 ? 1000000 : 1000000000) * (int64_t)86400, days = v / day, part = v % day;
        if (part < 0) { part += day; days--; }
        day_text(o, days);
        buf_say(o, " ");
        time_text(o, part, l->unit);
        if (l->as == AS_MOMENT) buf_say(o, "+00:00");
    } else if (l->as == AS_DECIMAL) whole_text(o, v < 0 ? -(unsigned __int128)(__int128)v : (unsigned __int128)v, v < 0, l->scale);
    else if (l->as == AS_COUNT && l->type == P_INT64) whole_text(o, (uint64_t)v, false, 0);
    else { snprintf(out, sizeof out, "%lld", (long long)v); buf_say(o, out); }
}

static size_t wide(const Leaf *l) { return l->type == P_INT32 || l->type == P_FLOAT ? 4 : l->type == P_INT64 || l->type == P_DOUBLE ? 8 : l->type == P_INT96 ? 12 : l->type == P_FIXED ? (size_t)l->width : 0; }

typedef struct { const uint8_t *p; uint32_t n; } Spot;

// Finds where every value of a page lies. Values that have to be put together go into `made`.
static bool places(const Leaf *l, int encoding, const uint8_t *p, const uint8_t *end, uint64_t n, Spot *out, const Spot *dict, uint64_t dict_many, Buf *made) {
    size_t w = wide(l);
    if (encoding == 2 || encoding == 8) {
        if (n == 0) return true;
        if (p >= end || !dict) return false;
        int width = *p++;
        uint32_t *index = malloc((n + 1) * sizeof *index);
        if (!index) abort();
        bool ok = runs(&p, end, width, index, n);
        for (uint64_t i = 0; ok && i < n; i++) { if (index[i] >= dict_many) ok = false; else out[i] = dict[index[i]]; }
        free(index);
        return ok;
    }
    if (encoding == 0) {
        if (l->type == P_BOOL) {
            if ((uint64_t)(end - p) < (n + 7) / 8) return false;
            static const uint8_t two[2] = { 0, 1 };
            for (uint64_t i = 0; i < n; i++) out[i] = (Spot){ &two[p[i / 8] >> (i % 8) & 1], 1 };
            return true;
        }
        for (uint64_t i = 0; i < n; i++) {
            size_t size = w;
            if (l->type == P_BYTES) { if (end - p < 4) return false; uint32_t k; memcpy(&k, p, 4); size = k; p += 4; }
            if ((size_t)(end - p) < size) return false;
            out[i] = (Spot){ p, (uint32_t)size };
            p += size;
        }
        return true;
    }
    if (encoding == 3 && l->type == P_BOOL) {
        if (end - p < 4) return false;
        p += 4;
        uint32_t *bits = malloc((n + 1) * sizeof *bits);
        if (!bits) abort();
        static const uint8_t two[2] = { 0, 1 };
        bool ok = runs(&p, end, 1, bits, n);
        for (uint64_t i = 0; ok && i < n; i++) out[i] = (Spot){ &two[bits[i] & 1], 1 };
        free(bits);
        return ok;
    }
    if (encoding == 5 && (l->type == P_INT32 || l->type == P_INT64)) {
        int64_t *v = NULL;
        uint64_t many = 0;
        bool ok = steps(&p, end, &v, &many, n) && many == n;
        if (ok) {
            buf_room(made, n * 8 + 1);
            for (uint64_t i = 0; i < n; i++) { memcpy(made->data + i * 8, &v[i], 8); out[i] = (Spot){ (uint8_t *)made->data + i * 8, (uint32_t)w }; }
        }
        free(v);
        return ok;
    }
    // Only texts are packed like this. A number would be read past its end.
    if ((encoding == 6 || encoding == 7) && (l->type == P_BYTES || (l->type == P_FIXED && encoding == 7))) {
        // The lengths come first, and in 7 also how much each value shares with the one before.
        int64_t *shared = NULL, *lengths = NULL;
        uint64_t a = n, b = 0, total = 0;
        bool ok = (encoding == 6 || (steps(&p, end, &shared, &a, n) && a == n)) && steps(&p, end, &lengths, &b, n) && b == n;
        for (uint64_t i = 0; ok && i < n; i++) {
            int64_t back = shared ? shared[i] : 0, before = i && shared ? shared[i - 1] + lengths[i - 1] : 0;
            if (l->type == P_FIXED && back + lengths[i] != (int64_t)w) ok = false;
            if (lengths[i] < 0 || back < 0 || (shared && back > before) || lengths[i] > INT32_MAX || back > INT32_MAX) ok = false;
            total += (uint64_t)(back + lengths[i]);
            if (total > (uint64_t)4 << 30) ok = false;
        }
        if (ok && encoding == 7) buf_room(made, total + 1);
        size_t at = 0;
        for (uint64_t i = 0; ok && i < n; i++) {
            if ((int64_t)(end - p) < lengths[i]) { ok = false; break; }
            if (encoding == 6) out[i] = (Spot){ p, (uint32_t)lengths[i] };
            else {
                if (shared[i]) memcpy(made->data + at, out[i - 1].p, (size_t)shared[i]);
                memcpy(made->data + at + shared[i], p, (size_t)lengths[i]);
                out[i] = (Spot){ (uint8_t *)made->data + at, (uint32_t)(shared[i] + lengths[i]) };
                at += (size_t)(shared[i] + lengths[i]);
            }
            p += lengths[i];
        }
        free(shared);
        free(lengths);
        return ok;
    }
    if (encoding == 9 && w) {
        // All first bytes of the values, then all second ones.
        if ((uint64_t)(end - p) / w < n) return false;
        buf_room(made, n * w + 1);
        for (uint64_t i = 0; i < n; i++) { for (size_t k = 0; k < w; k++) made->data[i * w + k] = (char)p[k * n + i]; out[i] = (Spot){ (uint8_t *)made->data + i * w, (uint32_t)w }; }
        return true;
    }
    return false;
}

static bool unpack(int codec, const uint8_t *p, size_t n, size_t size, Buf *out) {
    out->len = 0;
    if (size > (size_t)4 << 30) return false;
    // It grows as the bytes come, because a damaged file can claim any size.
    buf_room(out, (size < 1u << 20 ? size : 1u << 20) + 16);
    bool ok = codec == 1 ? snappy_unpack(p, n, out, size) : codec == 2 ? inflate_memory(p, n, 1, out, size) : codec == 6 ? zstd_unpack(p, n, out, size) : codec == 7 ? lz4_unpack(p, n, out, size) : false;
    return ok && out->len == size;
}

static void row_ends(Filled *f, bool there) {
    if (f->rows == f->room) {
        f->room = f->room ? f->room * 2 : 4096;
        f->ends = realloc(f->ends, f->room * sizeof *f->ends);
        f->there = realloc(f->there, f->room);
        if (!f->ends || !f->there) abort();
    }
    f->there[f->rows] = there;
    f->ends[f->rows++] = f->text.len;
}

static int bits_for(int most) { int n = 0; while (most >> n) n++; return n; }

static bool list_word(const Leaf *l) { return l->type == P_BOOL || (l->as != AS_DATE && l->as != AS_TIME && l->as != AS_STAMP && l->as != AS_MOMENT && l->as != AS_UUID && l->as != AS_JSON && l->type != P_BYTES && l->type != P_INT96 && (l->type != P_FIXED || l->as == AS_DECIMAL)); }

static bool chunk_read(File *f, const Leaf *l, const Chunk *c, Filled *out, uint64_t rows) {
    // The names of the ways to pack, as the format counts them.
    static const char *const codecs[] = { "", "snappy", "gzip", "LZO", "Brotli", "an old LZ4", "zstd", "LZ4" };
    if (c->codec < 0 || c->codec > 7 || c->codec == 3 || c->codec == 4 || c->codec == 5) {
        char why[120];
        snprintf(why, sizeof why, "This file is packed with %s, which cannot be read here.", c->codec >= 0 && c->codec < 8 ? codecs[c->codec] : "something new");
        return source_fail(f->s, why);
    }
    uint64_t from = c->dict && c->dict < c->at ? c->dict : c->at;
    if (from > f->size || c->size > f->size - from) return source_fail(f->s, "This Parquet file is damaged.");
    In in = { f->map + from, f->map + from + c->size, false };
    Buf page = { 0 }, dict_page = { 0 }, made = { 0 }, dict_made = { 0 }, word = { 0 };
    Spot *dict = NULL, *spots = NULL;
    uint32_t *defs = NULL, *reps = NULL;
    uint64_t dict_many = 0, seen = 0, room = 0;
    bool ok = true, begun = false, first = true;
    while (ok && seen < c->values && in.p < in.end) {
        int id = 0, t, kind = -1, encoding = 0, def_bytes = 0, rep_bytes = 0;
        uint64_t plain = 0, packed = 0, values = 0;
        bool is_packed = true, second = false;
        while ((t = field(&in, &id)) && !in.bad) {
            if (id == 1) kind = (int)zigzag(&in);
            else if (id == 2) plain = (uint64_t)zigzag(&in);
            else if (id == 3) packed = (uint64_t)zigzag(&in);
            else if (t == 12 && (id == 5 || id == 7 || id == 8)) {
                int k = 0, x;
                second = id == 8;
                while ((x = field(&in, &k)) && !in.bad) {
                    if (k == 1) values = (uint64_t)zigzag(&in);
                    else if (k == 2 && id != 8) encoding = (int)zigzag(&in);
                    else if (k == 4 && id == 8) encoding = (int)zigzag(&in);
                    else if (k == 5 && id == 8) def_bytes = (int)zigzag(&in);
                    else if (k == 6 && id == 8) rep_bytes = (int)zigzag(&in);
                    else if (k == 7 && id == 8) is_packed = x == 1;
                    else skip(&in, x, 0);
                }
            } else skip(&in, t, 0);
        }
        if (in.bad || packed > (uint64_t)(in.end - in.p) || values > 1u << 27 || (!l->most_rep && kind != 2 && values > rows - out->rows) || def_bytes < 0 || rep_bytes < 0) { ok = false; break; }
        const uint8_t *p = in.p, *end = p + packed;
        in.p = end;
        if (kind == 2) {
            // The values that others point at.
            if (c->codec) { if (!unpack(c->codec, p, packed, plain, &dict_page)) { ok = false; break; } p = (uint8_t *)dict_page.data; end = p + dict_page.len; }
            if (values > ((uint64_t)(end - p) + 1) * 8) { ok = false; break; }
            free(dict);
            dict = malloc((values + 1) * sizeof *dict);
            if (!dict) abort();
            dict_many = values;
            ok = places(l, 0, p, end, values, dict, NULL, 0, &dict_made);
            continue;
        }
        if (kind != 0 && kind != 3) continue;
        if (values > room) {
            room = values;
            defs = realloc(defs, (room + 1) * sizeof *defs);
            reps = realloc(reps, (room + 1) * sizeof *reps);
            spots = realloc(spots, (room + 1) * sizeof *spots);
            if (!defs || !reps || !spots) abort();
        }
        if (second) {
            uint64_t levels = (uint64_t)def_bytes + (uint64_t)rep_bytes;
            if (levels > packed || plain < levels) { ok = false; break; }
            const uint8_t *r = p, *d = p + rep_bytes;
            ok = (l->most_rep == 0 || runs(&r, d, bits_for(l->most_rep), reps, values)) && (l->most_def == 0 || runs(&d, p + levels, bits_for(l->most_def), defs, values));
            p += levels;
            if (ok && c->codec && is_packed && plain > levels) { ok = unpack(c->codec, p, packed - levels, plain - levels, &page); p = (uint8_t *)page.data; end = p + page.len; }
        } else {
            if (c->codec) { if (!unpack(c->codec, p, packed, plain, &page)) { ok = false; break; } p = (uint8_t *)page.data; end = p + page.len; }
            for (int turn = 0; ok && turn < 2; turn++) {
                int most = turn ? l->most_def : l->most_rep;
                if (!most) continue;
                uint32_t n;
                if (end - p < 4) { ok = false; break; }
                memcpy(&n, p, 4);
                p += 4;
                if (n > (size_t)(end - p)) { ok = false; break; }
                const uint8_t *q = p;
                ok = runs(&q, p + n, bits_for(most), turn ? defs : reps, values);
                p += n;
            }
        }
        if (!ok) break;
        uint64_t there = values;
        if (l->most_def) { there = 0; for (uint64_t i = 0; i < values; i++) there += defs[i] == (uint32_t)l->most_def; }
        if (!places(l, encoding, p, end, there, spots, dict, dict_many, &made)) { ok = false; break; }
        const Spot *next = spots;
        for (uint64_t i = 0; i < values; i++) {
            bool is = !l->most_def || defs[i] == (uint32_t)l->most_def;
            if (!l->most_rep) {
                if (is) { value_text(&out->text, l, next->p, next->n); next++; }
                row_ends(out, is);
                continue;
            }
            // A list becomes one text, the way JSON writes it.
            if (reps[i] == 0) {
                if (begun) { if (out->there[out->rows]) buf_say(&out->text, "]"); bool was = out->there[out->rows]; row_ends(out, was); }
                begun = true;
                if (out->rows == out->room) { row_ends(out, false); out->rows--; }
                out->there[out->rows] = defs[i] + 1 >= (uint32_t)l->list_def;
                if (defs[i] + 1 >= (uint32_t)l->list_def) buf_say(&out->text, "[");
                first = true;
            }
            if (defs[i] >= (uint32_t)l->list_def) {
                if (!first) buf_say(&out->text, ", ");
                first = false;
                if (!is) buf_say(&out->text, "null");
                else {
                    word.len = 0;
                    value_text(&word, l, next->p, next->n);
                    next++;
                    if ((list_word(l) && word.len && word.data[word.len - 1] != 'N' && word.data[word.len - 1] != 'y') || (l->as == AS_JSON && is_json(word.data, word.len))) buf_add(&out->text, word.data, word.len);
                    else json_text(&out->text, word.data ? word.data : "", word.len);
                }
            }
        }
        seen += values;
    }
    if (ok && begun) { bool was = out->there[out->rows]; if (was) buf_say(&out->text, "]"); row_ends(out, was); }
    ok = ok && out->rows == rows;
    free(page.data); free(dict_page.data); free(made.data); free(dict_made.data); free(word.data);
    free(dict); free(spots); free(defs); free(reps);
    return ok || source_fail(f->s, "This Parquet file is damaged, or uses something that cannot be read here.");
}

static void word_for(const Leaf *l, char *out, size_t room) {
    if (l->most_rep) snprintf(out, room, "list");
    else if (l->type == P_BOOL) snprintf(out, room, "bool");
    else if (l->as == AS_DATE) snprintf(out, room, "date 0");
    else if (l->as == AS_STAMP || l->type == P_INT96) snprintf(out, room, "stamp 0");
    else if (l->as == AS_MOMENT) snprintf(out, room, "moment 0");
    else if (l->as == AS_DECIMAL) snprintf(out, room, "exact %d %d", l->digits, l->scale);
    else if (l->as == AS_JSON) snprintf(out, room, "json");
    else if (l->as == AS_UUID) snprintf(out, room, "uuid");
    else if (l->as == AS_TEXT || l->as == AS_TIME) snprintf(out, room, "text");
    else if (l->type == P_INT32) snprintf(out, room, "whole");
    else if (l->type == P_INT64) snprintf(out, room, l->as == AS_COUNT ? "exact 20 0" : "whole");
    else if (l->type == P_FLOAT || l->type == P_DOUBLE) snprintf(out, room, "real");
    else snprintf(out, room, "bytes");
}

bool parquet_read(Source *s) {
    File f = { .s = s };
    s->stopped = false;
    int fd = open(s->path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return source_fail(s, strerror(errno));
    f.size = s->size;
    if (f.size > 12) { void *map = mmap(NULL, f.size, PROT_READ, MAP_PRIVATE, fd, 0); if (map != MAP_FAILED) f.map = map; }
    close(fd);
    uint32_t tail = 0;
    if (f.map) memcpy(&tail, f.map + f.size - 8, 4);
    if (!f.map || memcmp(f.map, "PAR1", 4) || memcmp(f.map + f.size - 4, "PAR1", 4) || tail > f.size - 12) source_fail(s, f.map && !memcmp(f.map + f.size - 4, "PARE", 4) ? "This Parquet file is encrypted." : "This is not a Parquet file, or it is damaged.");
    else {
        In in = { f.map + f.size - 8 - tail, f.map + f.size - 8, false };
        if (!about(&f, &in)) source_fail(s, "This Parquet file is damaged.");
    }
    if (!s->problem) {
        source_columns(s, (uint32_t)f.count);
        for (uint32_t i = 0; i < f.count; i++) {
            char word[40];
            word_for(&f.leaves[i], word, sizeof word);
            source_name(s, i, f.leaves[i].name, strlen(f.leaves[i].name));
            s->types[i] = copy_text(f.leaves[i].unread ? "nothing" : word);
        }
    }
    Filled *filled = calloc(f.count + 1, sizeof *filled);
    if (!filled) abort();
    uint64_t row = 0, passed = 0;
    for (size_t g = 0; g < f.many; g++) s->total += f.groups[g].rows;
    for (size_t g = 0; g < f.many && !s->problem && !s->stopped; g++) {
        Group *one = &f.groups[g];
        for (size_t i = 0; i < f.count && !s->problem; i++) {
            filled[i].text.len = 0;
            filled[i].rows = 0;
            if (!f.leaves[i].unread) chunk_read(&f, &f.leaves[i], &one->chunks[i], &filled[i], one->rows);
            passed += one->chunks[i].size;
            // The bytes of a group count when its rows go on, so nothing looks finished too early.
        }
        for (uint64_t y = 0; y < one->rows && !s->problem; y++) {
            s->line = ++row;
            s->count = (uint32_t)f.count;
            for (size_t i = 0; i < f.count; i++) {
                Filled *c = &filled[i];
                if (f.leaves[i].unread || !c->there[y]) { s->cells[i] = (Cell){ "", 0, true, false }; continue; }
                uint64_t from = y ? c->ends[y - 1] : 0;
                s->cells[i] = (Cell){ c->text.data + from, c->ends[y] - from, false, false };
            }
            if (!source_row(s)) break;
        }
        if (s->seen) *s->seen = passed;
        // What was read of the file need not stay in memory.
        madvise((void *)f.map, f.size, MADV_DONTNEED);
    }
    for (size_t i = 0; i < f.count; i++) { free(filled[i].text.data); free(filled[i].ends); free(filled[i].there); free(f.leaves[i].name); }
    for (size_t i = 0; i < f.many; i++) free(f.groups[i].chunks);
    free(filled);
    free(f.groups);
    free(f.leaves);
    if (f.map) munmap((void *)f.map, f.size);
    return !s->problem;
}
