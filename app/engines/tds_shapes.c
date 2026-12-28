// The types that SQL Server builds out of .NET: places in a tree, and shapes on a plane or on the globe. Their bytes are
// described in [MS-SSCLRT]. They are written the way `ToString()` does it.
#include "tds.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { const uint8_t *p; size_t bits, at; } Bits;

static unsigned bit(Bits *b) {
    if (b->at >= b->bits) { b->at++; return 0; }
    unsigned v = b->p[b->at / 8] >> (7 - b->at % 8) & 1;
    b->at++;
    return v;
}

// How a step of a path is written. `x` is a bit of the number, `T` says whether the step ends here, and the rest is fixed.
static const struct { const char *form; int64_t least; } steps[] = {
    { "01xxT", 0 }, { "100xxT", 4 }, { "101xxxT", 8 }, { "110xx0x1xxxT", 16 }, { "1110xxx0xxx0x1xxxT", 80 }, { "11110xxxxx0xxx0x1xxxT", 1104 },
    { "111110xxxxxxxxxxxxxxxxxxx0xxxxxx0xxx0x1xxxT", 5200 }, { "111111xxxxxxxxxxxxxx0xxxxxxxxxxxxxxxxxxxxx0xxxxxx0xxx0x1xxxT", INT64_C(4294972496) },
    { "00111xxxT", -8 }, { "0010xx0x1xxxT", -72 }, { "000110xxxxx0xxx0x1xxxT", -4168 }, { "000101xxxxxxxxxxxxxxxxxxx0xxxxxx0xxx0x1xxxT", INT64_C(-4294971464) },
    { "000100xxxxxxxxxxxxxx0xxxxxxxxxxxxxxxxxxxxx0xxxxxx0xxx0x1xxxT", INT64_C(-281479271682120) },
};

static bool path_text(const uint8_t *p, size_t n, Buf *out) {
    tds_add(out, "/", 1);
    Bits b = { p, n * 8, 0 };
    for (;;) {
        // What is left are zeros that fill the last byte.
        bool more = false;
        Bits rest = b;
        while (rest.at < rest.bits) if (bit(&rest)) { more = true; break; }
        if (!more) return b.bits - b.at < 8;
        bool found = false;
        for (size_t i = 0; i < sizeof steps / sizeof *steps && !found; i++) {
            Bits t = b;
            int64_t v = 0;
            bool ends = false, fits = true;
            for (const char *f = steps[i].form; *f && fits; f++) {
                unsigned one = bit(&t);
                if (*f == 'x') v = v << 1 | one;
                else if (*f == 'T') ends = one;
                else fits = one == (unsigned)(*f - '0');
            }
            if (!fits || t.at > t.bits) continue;
            char text[32];
            // A step with more behind a dot is kept one higher.
            int len = snprintf(text, sizeof text, "%lld%c", (long long)(steps[i].least + v - !ends), ends ? '/' : '.');
            tds_add(out, text, (size_t)len);
            b = t;
            found = true;
        }
        if (!found) return false;
    }
}

enum { HAS_Z = 1, HAS_M = 2, ONE_POINT = 8, ONE_LINE = 16 };
enum { POINT = 1, LINE, POLYGON, POINTS, LINES, POLYGONS, MANY, ARCS, COMPOUND, CURVED, GLOBE };

typedef struct {
    const uint8_t *p, *points, *z, *m, *figures, *shapes, *segments;
    size_t left;
    uint32_t npoints, nfigures, nshapes, nsegments;
    uint8_t version;
    bool round;
    Buf *out;
    // Where the figures of each shape end, and how far the segments of curves were read.
    uint32_t *ends, figure, segment;
    // A few bytes could name the same points again and again, so the text may not grow without an end.
    size_t most;
} Shape;

static const uint8_t *piece(Shape *s, uint64_t count, size_t size) {
    if (count > s->left / size) return NULL;
    const uint8_t *at = s->p;
    s->p += count * size;
    s->left -= count * size;
    return at;
}

static bool number(Shape *s, uint32_t *n) {
    const uint8_t *p = piece(s, 1, 4);
    if (!p) return false;
    *n = (uint32_t)tds_le(p, 4);
    return true;
}

static void say(Shape *s, const char *text) { tds_add(s->out, text, strlen(text)); }

static uint64_t times(uint64_t a, uint64_t b, int *exponent) {
    uint64_t v = (a >> 32) * (b >> 32) + ((a >> 32) * (uint32_t)b >> 32) + ((uint32_t)a * (b >> 32) >> 32);
    if (v >> 63) return v;
    --*exponent;
    return v << 1;
}

// What the server takes the fifteen digits `d` for, in 0.d times ten to the `scale`. Its .NET is off by the last bit for
// some numbers, and writes seventeen digits for those. So its way is followed here to the bit.
static double server_real(const char *d, int scale) {
    static const uint64_t ten[2][15] = {
        { 0xa000000000000000, 0xc800000000000000, 0xfa00000000000000, 0x9c40000000000000, 0xc350000000000000, 0xf424000000000000, 0x9896800000000000,
          0xbebc200000000000, 0xee6b280000000000, 0x9502f90000000000, 0xba43b74000000000, 0xe8d4a51000000000, 0x9184e72a00000000, 0xb5e620f480000000, 0xe35fa931a0000000 },
        { 0xcccccccccccccccd, 0xa3d70a3d70a3d70b, 0x83126e978d4fdf3c, 0xd1b71758e219652e, 0xa7c5ac471b478425, 0x8637bd05af6c69b7, 0xd6bf94d5e57a42be,
          0xabcc77118461ceff, 0x89705f4136b4a599, 0xdbe6fecebdedd5c2, 0xafebff0bcb24ab02, 0x8cbccc096f5088cf, 0xe12e13424bb40e18, 0xb424dc35095cd813, 0x901d7cf73ab0acdc },
    };
    static const int ten_bits[] = { 4, 7, 10, 14, 17, 20, 24, 27, 30, 34, 37, 40, 44, 47, 50 };
    // The same for ten to the 16 and to the 32.
    static const uint64_t more[2][2] = { { 0x8e1bc9bf04000000, 0x9dc5ada82b70b59e }, { 0xe69594bec44de160, 0xcfb11ead453994c3 } };
    static const int more_bits[] = { 54, 107 };
    uint64_t v = strtoull(d, NULL, 10);
    int far = abs(scale - 15), exponent = 64;
    bool less = scale < 15;
    if (!v) return 0;
    while (!(v >> 63)) { v <<= 1; exponent--; }
    int i = far & 15, k = far >> 4;
    if (i) { exponent += less ? 1 - ten_bits[i - 1] : ten_bits[i - 1]; v = times(v, ten[less][i - 1], &exponent); }
    if (k) { exponent += less ? 1 - more_bits[k - 1] : more_bits[k - 1]; v = times(v, more[less][k - 1], &exponent); }
    if (v & 1 << 10) {
        uint64_t up = v + 1023 + (v >> 11 & 1);
        if (up < v) { up = up >> 1 | (uint64_t)1 << 63; exponent++; }
        v = up;
    }
    return ldexp((double)(v >> 11), exponent - 53);
}

// Whether fifteen digits are enough for the server.
static bool is_short(double v) {
    if (!isfinite(v)) return true;
    char text[40], digits[16];
    snprintf(text, sizeof text, "%.14e", fabs(v));
    digits[0] = text[0];
    memcpy(digits + 1, text + 2, 14);
    digits[15] = 0;
    int scale = atoi(text + 17) + 1;
    return abs(scale - 15) < 48 ? server_real(digits, scale) == fabs(v) : strtod(text, NULL) == fabs(v);
}

static double real(const uint8_t *p) {
    uint64_t bits = tds_le(p, 8);
    double v;
    memcpy(&v, &bits, 8);
    return v;
}

static bool no_number(const uint8_t *p) { return isnan(real(p)); }

static void amount(Shape *s, const uint8_t *p) {
    double v = real(p);
    if (isnan(v)) { say(s, "NULL"); return; }
    if (v == 0) { say(s, "0"); return; }
    // The server tries fifteen digits, and takes seventeen when those mean another number.
    char text[40];
    snprintf(text, sizeof text, "%.*g", is_short(v) ? 15 : 17, v);
    char *e = strchr(text, 'e');
    if (e) *e = 'E';
    say(s, text);
}

static void spot(Shape *s, uint32_t i) {
    const uint8_t *p = s->points + (size_t)i * 16;
    // The globe keeps the latitude first, and says the longitude first.
    amount(s, p + (s->round ? 8 : 0));
    say(s, " ");
    amount(s, p + (s->round ? 0 : 8));
    // A height that is missing is only said when a measure follows it.
    const uint8_t *z = s->z ? s->z + (size_t)i * 8 : NULL, *m = s->m ? s->m + (size_t)i * 8 : NULL;
    if (z && no_number(z)) z = NULL;
    if (m && no_number(m)) m = NULL;
    if (z || m) { say(s, " "); if (z) amount(s, z); else say(s, "NULL"); }
    if (m) { say(s, " "); amount(s, m); }
}

static bool spots(Shape *s, uint32_t from, uint32_t to) {
    if (from > to || to > s->npoints || s->out->len > s->most) return false;
    say(s, "(");
    for (uint32_t i = from; i < to; i++) { if (i > from) say(s, ", "); spot(s, i); }
    say(s, ")");
    return true;
}

static uint32_t first_point(const Shape *s, uint32_t figure) { return figure < s->nfigures ? (uint32_t)tds_le(s->figures + (size_t)figure * 5 + 1, 4) : s->npoints; }
static uint8_t kind_of(const Shape *s, uint32_t shape) { return s->shapes[(size_t)shape * 9 + 8]; }
static int32_t parent_of(const Shape *s, uint32_t shape) { return (int32_t)tds_le(s->shapes + (size_t)shape * 9, 4); }
static int32_t figure_of(const Shape *s, uint32_t shape) { return (int32_t)tds_le(s->shapes + (size_t)shape * 9 + 4, 4); }

// Where the figures of a shape end, which is where those of the next one begin.
static void find_ends(Shape *s) {
    s->ends = malloc((size_t)s->nshapes * sizeof *s->ends);
    if (!s->ends) abort();
    uint32_t end = s->nfigures;
    for (uint32_t i = s->nshapes; i--;) {
        s->ends[i] = end;
        if (figure_of(s, i) >= 0) end = (uint32_t)figure_of(s, i);
    }
}

// The segments of one curve that is made of lines and arcs. Neighbours of a kind share a bracket.
static bool compound(Shape *s, uint32_t figure) {
    uint32_t from = first_point(s, figure), to = first_point(s, figure + 1);
    // Every curve of this kind before it has used up some of the segments. They come in their order.
    if (figure < s->figure || figure >= s->nfigures) return false;
    uint32_t at = s->segment;
    for (; s->figure < figure; s->figure++) {
        uint32_t f = s->figure;
        if (s->figures[(size_t)f * 5] != 3) continue;
        if (first_point(s, f) > first_point(s, f + 1)) return false;
        uint32_t left = first_point(s, f + 1) - first_point(s, f);
        for (left = left ? left - 1 : 0; left && at < s->nsegments; at++) {
            uint32_t step = s->segments[at] & 1 ? 2 : 1;
            if (step > left) return false;
            left -= step;
        }
    }
    s->segment = at;
    say(s, "COMPOUNDCURVE (");
    for (bool first = true; from + 1 < to; first = false) {
        if (at >= s->nsegments) return false;
        bool arc = s->segments[at] & 1;
        uint32_t end = from;
        do { end += arc ? 2 : 1; at++; } while (end + 1 < to && at < s->nsegments && s->segments[at] == (arc ? 1 : 0));
        if (!first) say(s, ", ");
        if (arc) say(s, "CIRCULARSTRING ");
        if (end >= to || !spots(s, from, end + 1)) return false;
        from = end;
    }
    say(s, ")");
    return true;
}

static bool shape_text(Shape *s, uint32_t *at, bool named, int deep) {
    static const char *const names[] = { [POINT] = "POINT", "LINESTRING", "POLYGON", "MULTIPOINT", "MULTILINESTRING", "MULTIPOLYGON", "GEOMETRYCOLLECTION", "CIRCULARSTRING", "COMPOUNDCURVE", "CURVEPOLYGON", "FULLGLOBE" };
    uint32_t me = (*at)++;
    uint8_t kind = kind_of(s, me);
    if (kind < POINT || kind > GLOBE || deep > 64 || s->out->len > s->most) return false;
    if (kind == GLOBE) { say(s, "FULLGLOBE"); return true; }
    bool holds = kind >= POINTS && kind <= MANY;
    int32_t figure = figure_of(s, me);
    uint32_t end = s->ends[me];
    bool empty = holds ? !(*at < s->nshapes && parent_of(s, *at) == (int32_t)me) : figure < 0 || (uint32_t)figure >= end;
    if (kind == COMPOUND && !empty) return end <= s->nfigures && compound(s, (uint32_t)figure);
    if (named) { say(s, names[kind]); say(s, " "); }
    if (empty) { say(s, "EMPTY"); return true; }
    if (holds) {
        say(s, "(");
        for (bool first = true; *at < s->nshapes && parent_of(s, *at) == (int32_t)me; first = false) {
            if (!first) say(s, ", ");
            if (!shape_text(s, at, kind == MANY, deep + 1)) return false;
        }
        say(s, ")");
        return true;
    }
    if (end > s->nfigures) return false;
    if (kind != POLYGON && kind != CURVED) return spots(s, first_point(s, (uint32_t)figure), first_point(s, (uint32_t)figure + 1));
    say(s, "(");
    for (uint32_t f = (uint32_t)figure; f < end; f++) {
        if (f > (uint32_t)figure) say(s, ", ");
        uint8_t how = s->figures[(size_t)f * 5];
        if (kind == CURVED && s->version == 2 && how == 3) { if (!compound(s, f)) return false; continue; }
        if (kind == CURVED && s->version == 2 && how == 2) say(s, "CIRCULARSTRING ");
        if (!spots(s, first_point(s, f), first_point(s, f + 1))) return false;
    }
    say(s, ")");
    return true;
}

static bool drawn(bool round, const uint8_t *p, size_t n, Buf *out) {
    if (n < 6) return false;
    int32_t place = (int32_t)tds_le(p, 4);
    if (place == -1) return false;
    Shape s = { .p = p + 6, .left = n - 6, .version = p[4], .round = round, .out = out, .most = out->len + n * 16 + 4096 };
    uint8_t has = p[5];
    if (s.version != 1 && s.version != 2) return false;
    // The server leaves out in which system the numbers are. The usual one needs no word.
    if (place != (round ? 4326 : 0)) { char text[32]; snprintf(text, sizeof text, "SRID=%d;", place); say(&s, text); }
    bool one = has & ONE_POINT, line = has & ONE_LINE;
    if (one || line) s.npoints = one ? 1 : 2;
    else if (!number(&s, &s.npoints)) return false;
    if (!(s.points = piece(&s, s.npoints, 16))) return false;
    if (has & HAS_Z && !(s.z = piece(&s, s.npoints, 8))) return false;
    if (has & HAS_M && !(s.m = piece(&s, s.npoints, 8))) return false;
    if (one || line) {
        say(&s, one ? "POINT " : "LINESTRING ");
        return spots(&s, 0, s.npoints);
    }
    if (!number(&s, &s.nfigures) || !(s.figures = piece(&s, s.nfigures, 5))) return false;
    if (!number(&s, &s.nshapes) || !(s.shapes = piece(&s, s.nshapes, 9)) || !s.nshapes) return false;
    if (s.version == 2 && s.left) if (!number(&s, &s.nsegments) || !(s.segments = piece(&s, s.nsegments, 1))) return false;
    uint32_t at = 0;
    find_ends(&s);
    bool good = shape_text(&s, &at, true, 0) && at == s.nshapes;
    free(s.ends);
    return good;
}

bool tds_shape(TdsShape shape, const uint8_t *p, size_t n, Buf *text) {
    return shape == TDS_PATH ? path_text(p, n, text) : drawn(shape == TDS_ROUND, p, n, text);
}
