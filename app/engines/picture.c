// Turns the marks of a board into a PNG without a window, so agents can look at what they made and boards
// can be saved as pictures. Letters come from the fonts of the app, read here as plain TrueType.
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include "pack.h"
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { FACES = 4, MOST_SIDE = 8192, MOST_PIXELS = 40000000 };

typedef struct {
    uint8_t *data;
    size_t len;
    uint32_t cmap, glyf, loca, hmtx;
    uint32_t glyphs, wide, em;
    bool long_loca;
} Face;

typedef struct {
    int w, h;
    float scale;
    uint8_t *rgb;
    // How much each pixel changes the cover of those right of it, for one shape at a time.
    float *cover;
    // The stretches of each row that a shape touched, at most two. A line that turns twice crosses a row in two
    // places far apart, and nothing between them needs a look.
    struct Touched { int from[2], to[2]; } *touched;
    float x0, y0, x1, y1;
    // Where the tile lies, in pixels. Nothing is drawn outside of it.
    float left, top;
    int clip[4];
} Canvas;

static pthread_mutex_t one_at_a_time = PTHREAD_MUTEX_INITIALIZER;
static Face faces[FACES];
static uint8_t *made;
static size_t made_len;

// ---- Shapes ----

static const struct Touched untouched = {{INT_MAX, INT_MAX}, {-1, -1}};

static void touch(struct Touched *t, int from, int to) {
    for (int i = 0; i < 2; i++) {
        if (t->to[i] >= 0 && (from > t->to[i] + 64 || to < t->from[i] - 64)) continue;
        if (from < t->from[i]) t->from[i] = from;
        if (to > t->to[i]) t->to[i] = to;
        return;
    }
    // A third place joins the nearer one.
    int i = (from > t->to[0] ? from - t->to[0] : t->from[0] - to) <= (from > t->to[1] ? from - t->to[1] : t->from[1] - to) ? 0 : 1;
    if (from < t->from[i]) t->from[i] = from;
    if (to > t->to[i]) t->to[i] = to;
}

static void edge(Canvas *c, float ax, float ay, float bx, float by) {
    if (!isfinite(ax) || !isfinite(ay) || !isfinite(bx) || !isfinite(by)) return;
    c->x0 = fminf(c->x0, fminf(ax, bx)), c->x1 = fmaxf(c->x1, fmaxf(ax, bx));
    c->y0 = fminf(c->y0, fminf(ay, by)), c->y1 = fmaxf(c->y1, fmaxf(ay, by));
    if (ay == by) return;
    float way = 1;
    if (ay > by) {
        float t = ax; ax = bx; bx = t;
        t = ay; ay = by; by = t;
        way = -1;
    }
    float slope = (bx - ax) / (by - ay);
    if (by <= 0 || ay >= c->h) return;
    if (ay < 0) ax -= ay * slope, ay = 0;
    float x = ax;
    int last = (int)fminf((float)c->h, ceilf(by));
    for (int y = (int)ay; y < last; y++) {
        float *row = c->cover + (size_t)y * (size_t)(c->w + 2);
        float tall = fminf((float)(y + 1), by) - fmaxf((float)y, ay);
        if (tall <= 0) continue;
        float next = x + slope * tall, d = tall * way;
        // Left of the picture counts from its edge, and right of it does not matter.
        float a = fminf(fmaxf(fminf(x, next), 0), (float)c->w), b = fminf(fmaxf(fmaxf(x, next), 0), (float)c->w);
        x = next;
        int ai = (int)a, bi = (int)ceilf(b);
        int far = bi > ai + 1 ? bi : ai + 1;
        touch(&c->touched[y], ai, far);
        if (bi <= ai + 1) {
            float middle = 0.5f * (a + b) - (float)ai;
            row[ai] += d - d * middle;
            row[ai + 1] += d * middle;
        } else {
            float s = 1 / (b - a), af = a - (float)ai, first = 0.5f * s * (1 - af) * (1 - af), bf = b - (float)bi + 1, end = 0.5f * s * bf * bf;
            row[ai] += d * first;
            if (bi == ai + 2) {
                row[ai + 1] += d * (1 - first - end);
            } else {
                float second = s * (1.5f - af);
                row[ai + 1] += d * (second - first);
                for (int k = ai + 2; k < bi - 1; k++) row[k] += d * s;
                float most = second + (float)(bi - ai - 3) * s;
                row[bi - 1] += d * (1 - most - end);
            }
            row[bi] += d * end;
        }
    }
}

static void start(Canvas *c) { c->x0 = c->y0 = 1e30f, c->x1 = c->y1 = -1e30f; }

static void fill(Canvas *c, uint32_t color) {
    if (c->x1 < c->x0) return;
    int y0 = (int)fmaxf(0, floorf(c->y0)), y1 = (int)fminf((float)c->h, ceilf(c->y1) + 1);
    float r = (float)(color >> 16 & 255), g = (float)(color >> 8 & 255), b = (float)(color & 255);
    for (int y = y0; y < y1; y++) {
        float *row = c->cover + (size_t)y * (size_t)(c->w + 2), sum = 0;
        struct Touched t = c->touched[y];
        c->touched[y] = untouched;
        if (t.to[0] < 0) continue;
        if (t.to[1] >= 0 && t.from[1] < t.from[0]) t = (struct Touched){{t.from[1], t.from[0]}, {t.to[1], t.to[0]}};
        bool shown = y >= c->clip[1] && y < c->clip[3];
        int x = t.from[0];
        for (int i = 0; i < 2 && t.to[i] >= 0; i++) {
            // Between two stretches the cover stays as it is, so it is either nothing or the inside of a shape.
            if (t.from[i] > x && fabsf(sum) < 0.004f) x = t.from[i];
            int end = t.to[i] + 1, stop = end < c->w ? end : c->w;
            uint8_t *to = c->rgb + ((size_t)y * (size_t)c->w + (size_t)x) * 3;
            for (; x < stop; x++, to += 3) {
                sum += row[x];
                float a = fminf(fabsf(sum), 1);
                if (a < 0.004f || !shown || x < c->clip[0] || x >= c->clip[2]) continue;
                to[0] = (uint8_t)((float)to[0] + (r - (float)to[0]) * a + 0.5f);
                to[1] = (uint8_t)((float)to[1] + (g - (float)to[1]) * a + 0.5f);
                to[2] = (uint8_t)((float)to[2] + (b - (float)to[2]) * a + 0.5f);
            }
            memset(row + t.from[i], 0, (size_t)(end - t.from[i]) * sizeof *row);
        }
    }
}

// Goes round a circle or a part of one, from one angle to another.
static void bend(Canvas *c, float x, float y, float r, float from, float to, float *px, float *py) {
    int n = (int)fminf(fmaxf(ceilf(fabsf(to - from) * sqrtf(fmaxf(r, 1)) * 1.6f), 2), 200);
    for (int i = 0; i <= n; i++) {
        float a = from + (to - from) * (float)i / (float)n, nx = x + cosf(a) * r, ny = y + sinf(a) * r;
        if (!isnan(*px)) edge(c, *px, *py, nx, ny);
        *px = nx, *py = ny;
    }
}

static void rounded(Canvas *c, float x, float y, float w, float h, float r, bool back) {
    if (w <= 0 || h <= 0) return;
    r = fmaxf(0, fminf(r, fminf(w, h) / 2));
    const float q = (float)M_PI / 2;
    float cx[4] = {x + w - r, x + r, x + r, x + w - r}, cy[4] = {y + h - r, y + h - r, y + r, y + r};
    float px = NAN, py = NAN;
    for (int i = 0; i < 4; i++) {
        int k = back ? 3 - i : i;
        float a = q * (float)k, b = a + q;
        bend(c, cx[k], cy[k], r, back ? b : a, back ? a : b, &px, &py);
    }
    // Both ways round begin at the right end.
    edge(c, px, py, x + w, back ? cy[3] : cy[0]);
}

static void dot(Canvas *c, float x, float y, float r) {
    float px = NAN, py = NAN;
    bend(c, x, y, r, 0, 2 * (float)M_PI, &px, &py);
}

static void segment(Canvas *c, float ax, float ay, float bx, float by, float half) {
    float dx = bx - ax, dy = by - ay, far = sqrtf(dx * dx + dy * dy);
    if (far < 1e-4f) return;
    dx *= half / far, dy *= half / far;
    // The same way round as a dot, so where they overlap they add up instead of cancelling out.
    edge(c, ax + dy, ay - dx, bx + dy, by - dx);
    edge(c, bx + dy, by - dx, bx - dy, by + dx);
    edge(c, bx - dy, by + dx, ax - dy, ay + dx);
    edge(c, ax - dy, ay + dx, ax + dy, ay - dx);
}

static void stroke(Canvas *c, const float *p, size_t n, float half, bool dash) {
    if (!dash) {
        for (size_t i = 0; i + 1 < n; i++) {
            segment(c, p[i * 2], p[i * 2 + 1], p[i * 2 + 2], p[i * 2 + 3], half);
            if (i > 0 && half > 0.6f) dot(c, p[i * 2], p[i * 2 + 1], half);
        }
        return;
    }
    float on = 6 * c->scale, off = 4 * c->scale, at = 0;
    for (size_t i = 0; i + 1 < n; i++) {
        float ax = p[i * 2], ay = p[i * 2 + 1], dx = p[i * 2 + 2] - ax, dy = p[i * 2 + 3] - ay, far = sqrtf(dx * dx + dy * dy);
        if (!(far > 1e-4f) || far > 1e6f) continue;
        for (float gone = 0; gone < far;) {
            bool draws = at < on;
            float step = fminf((draws ? on : on + off) - at, far - gone);
            if (draws) segment(c, ax + dx * gone / far, ay + dy * gone / far, ax + dx * (gone + step) / far, ay + dy * (gone + step) / far, half);
            gone += fmaxf(step, 0.01f), at += fmaxf(step, 0.01f);
            if (at >= on + off - 0.005f) at = 0;
        }
    }
}

// ---- Letters ----

static uint32_t u16(const Face *f, size_t at) { return at + 2 <= f->len ? (uint32_t)(f->data[at] << 8 | f->data[at + 1]) : 0; }
static int s16(const Face *f, size_t at) { return (int16_t)u16(f, at); }
static uint32_t u32(const Face *f, size_t at) { return u16(f, at) << 16 | u16(f, at + 2); }

static bool face_from(Face *f, const char *folder, const char *name) {
    char path[4400];
    snprintf(path, sizeof path, "%s/%s", folder, name);
    FILE *in = fopen(path, "rb");
    if (!in) return false;
    long size = fseek(in, 0, SEEK_END) == 0 ? ftell(in) : -1;
    if (size <= 0 || size > 20000000 || fseek(in, 0, SEEK_SET) != 0 || !(f->data = malloc((size_t)size))) { fclose(in); return false; }
    f->len = fread(f->data, 1, (size_t)size, in);
    fclose(in);
    uint32_t head = 0, maxp = 0, hhea = 0, cmap = 0;
    for (uint32_t i = 0; i < u16(f, 4); i++) {
        size_t at = 12 + (size_t)i * 16;
        if (at + 16 > f->len) break;
        uint32_t where = u32(f, at + 8);
        if (!memcmp(f->data + at, "head", 4)) head = where;
        if (!memcmp(f->data + at, "maxp", 4)) maxp = where;
        if (!memcmp(f->data + at, "hhea", 4)) hhea = where;
        if (!memcmp(f->data + at, "cmap", 4)) cmap = where;
        if (!memcmp(f->data + at, "glyf", 4)) f->glyf = where;
        if (!memcmp(f->data + at, "loca", 4)) f->loca = where;
        if (!memcmp(f->data + at, "hmtx", 4)) f->hmtx = where;
    }
    f->em = u16(f, (size_t)head + 18), f->long_loca = u16(f, (size_t)head + 50) != 0;
    f->glyphs = u16(f, (size_t)maxp + 4), f->wide = u16(f, (size_t)hhea + 34);
    for (uint32_t i = 0; i < u16(f, (size_t)cmap + 2); i++) {
        uint32_t at = cmap + u32(f, (size_t)cmap + 8 + (size_t)i * 8);
        if (u16(f, at) == 4) f->cmap = at;
    }
    if (head && maxp && hhea && f->glyf && f->loca && f->hmtx && f->cmap && f->em && f->wide) return true;
    free(f->data);
    f->data = NULL, f->len = 0;
    return false;
}

static uint32_t glyph_of(const Face *f, uint32_t letter) {
    if (letter > 0xffff) return 0;
    uint32_t twice = u16(f, (size_t)f->cmap + 6);
    size_t ends = (size_t)f->cmap + 14, starts = ends + twice + 2, deltas = starts + twice, ranges = deltas + twice;
    for (uint32_t i = 0; i < twice; i += 2) {
        if (u16(f, ends + i) < letter) continue;
        uint32_t from = u16(f, starts + i), range = u16(f, ranges + i);
        if (from > letter) return 0;
        if (!range) return (letter + u16(f, deltas + i)) & 0xffff;
        uint32_t g = u16(f, ranges + i + range + (size_t)(letter - from) * 2);
        return g ? (g + u16(f, deltas + i)) & 0xffff : 0;
    }
    return 0;
}

static float advance(const Face *f, uint32_t g) {
    return (float)u16(f, (size_t)f->hmtx + (size_t)(g < f->wide ? g : f->wide - 1) * 4) / (float)f->em;
}

typedef struct { float xx, xy, yx, yy, x, y; } Turn;

static void curve(Canvas *c, float ax, float ay, float mx, float my, float bx, float by) {
    int n = (int)fminf(fmaxf(ceilf(sqrtf(fabsf(ax - 2 * mx + bx) + fabsf(ay - 2 * my + by)) * 1.5f), 1), 24);
    float px = ax, py = ay;
    for (int i = 1; i <= n; i++) {
        float t = (float)i / (float)n, u = 1 - t, x = u * u * ax + 2 * u * t * mx + t * t * bx, y = u * u * ay + 2 * u * t * my + t * t * by;
        edge(c, px, py, x, y);
        px = x, py = y;
    }
}

static void glyph(Canvas *c, const Face *f, uint32_t g, Turn t, int deep) {
    if (g >= f->glyphs || deep > 5) return;
    uint32_t from = f->long_loca ? u32(f, (size_t)f->loca + (size_t)g * 4) : u16(f, (size_t)f->loca + (size_t)g * 2) * 2;
    uint32_t to = f->long_loca ? u32(f, (size_t)f->loca + (size_t)g * 4 + 4) : u16(f, (size_t)f->loca + (size_t)g * 2 + 2) * 2;
    if (to <= from) return;
    size_t at = (size_t)f->glyf + from;
    int parts = s16(f, at);
    at += 10;
    if (parts < 0) {
        // Made of other letters, such as an e and its accent.
        for (uint32_t more = 32; more & 32;) {
            if (at + 4 > f->len) return;
            more = u16(f, at);
            uint32_t other = u16(f, at + 2);
            at += 4;
            float x, y, xx = 1, xy = 0, yx = 0, yy = 1;
            if (more & 1) x = (float)s16(f, at), y = (float)s16(f, at + 2), at += 4;
            else x = (float)(int8_t)(u16(f, at) >> 8), y = (float)(int8_t)(u16(f, at) & 255), at += 2;
            if (more & 8) xx = yy = (float)s16(f, at) / 16384, at += 2;
            else if (more & 64) xx = (float)s16(f, at) / 16384, yy = (float)s16(f, at + 2) / 16384, at += 4;
            else if (more & 128) xx = (float)s16(f, at) / 16384, xy = (float)s16(f, at + 2) / 16384, yx = (float)s16(f, at + 4) / 16384, yy = (float)s16(f, at + 6) / 16384, at += 8;
            if (!(more & 2)) x = y = 0;
            Turn n = {t.xx * xx + t.yx * xy, t.xy * xx + t.yy * xy, t.xx * yx + t.yx * yy, t.xy * yx + t.yy * yy, t.x + t.xx * x + t.yx * y, t.y + t.xy * x + t.yy * y};
            glyph(c, f, other, n, deep + 1);
        }
        return;
    }
    if (parts == 0) return;
    size_t ends = at;
    uint32_t n = u16(f, ends + (size_t)(parts - 1) * 2) + 1;
    at = ends + (size_t)parts * 2;
    at += 2 + u16(f, at);
    if (n > 4000) return;
    uint8_t *flags = malloc(n);
    float *p = malloc((size_t)n * 2 * sizeof *p);
    if (!flags || !p) { free(flags), free(p); return; }
    for (uint32_t i = 0; i < n;) {
        uint8_t flag = at < f->len ? f->data[at++] : 0;
        uint32_t times = flag & 8 && at < f->len ? f->data[at++] + 1u : 1;
        while (times-- && i < n) flags[i++] = flag;
    }
    for (int axis = 0; axis < 2; axis++) {
        int v = 0, small = axis ? 4 : 2, same = axis ? 32 : 16;
        for (uint32_t i = 0; i < n; i++) {
            if (flags[i] & small) { int d = at < f->len ? f->data[at] : 0; at++; v += flags[i] & same ? d : -d; }
            else if (!(flags[i] & same)) v += s16(f, at), at += 2;
            p[i * 2 + (uint32_t)axis] = (float)v;
        }
    }
    for (uint32_t i = 0; i < n; i++) {
        float x = p[i * 2], y = p[i * 2 + 1];
        p[i * 2] = t.x + t.xx * x + t.yx * y, p[i * 2 + 1] = t.y + t.xy * x + t.yy * y;
    }
    uint32_t first = 0;
    for (int k = 0; k < parts; k++) {
        uint32_t last = u16(f, ends + (size_t)k * 2);
        if (last >= n || last < first) break;
        uint32_t count = last - first + 1;
#define X(i) p[(first + (i) % count) * 2]
#define Y(i) p[(first + (i) % count) * 2 + 1]
#define ON(i) (flags[first + (i) % count] & 1)
        float sx, sy;
        uint32_t base = 0;
        while (base < count && !ON(base)) base++;
        if (base == count) base = 0, sx = (X(0) + X(count - 1)) / 2, sy = (Y(0) + Y(count - 1)) / 2;
        else sx = X(base), sy = Y(base), base++;
        float x = sx, y = sy;
        for (uint32_t i = 0; i < count; i++) {
            uint32_t j = base + i;
            if (ON(j)) { edge(c, x, y, X(j), Y(j)); x = X(j), y = Y(j); continue; }
            float ex = ON(j + 1) ? X(j + 1) : (X(j) + X(j + 1)) / 2, ey = ON(j + 1) ? Y(j + 1) : (Y(j) + Y(j + 1)) / 2;
            if (i + 1 == count) ex = sx, ey = sy;
            curve(c, x, y, X(j), Y(j), ex, ey);
            x = ex, y = ey;
        }
        edge(c, x, y, sx, sy);
#undef X
#undef Y
#undef ON
        first = last + 1;
    }
    free(flags), free(p);
}

static uint32_t letter_at(const uint8_t *s, size_t n, size_t *i) {
    uint32_t a = s[(*i)++];
    int more = a >= 0xf0 ? 3 : a >= 0xe0 ? 2 : a >= 0xc0 ? 1 : 0;
    if (more) a &= 0x3fu >> more;
    while (more-- && *i < n) a = a << 6 | (s[(*i)++] & 0x3f);
    return a;
}

static void words(Canvas *c, const Face *f, const uint8_t *s, size_t n, float x, float y, float size, uint32_t color) {
    float k = size / (float)f->em;
    for (size_t i = 0; i < n;) {
        uint32_t letter = letter_at(s, n, &i), g = glyph_of(f, letter);
        start(c);
        if (g || letter <= ' ') glyph(c, f, g, (Turn){k, 0, 0, -k, x, y}, 0);
        // A letter the font lacks is an empty box, as elsewhere.
        else rounded(c, x + size * 0.08f, y - size * 0.68f, size * 0.42f, size * 0.68f, 0, false), rounded(c, x + size * 0.14f, y - size * 0.62f, size * 0.3f, size * 0.56f, 0, true);
        if (letter > ' ') fill(c, color);
        x += (g || letter <= ' ' ? advance(f, letter < ' ' ? glyph_of(f, ' ') : g) : 0.58f) * size;
    }
}

// ---- PNG ----

typedef struct { uint8_t *data; size_t len, cap; uint64_t bits; int held; bool full; } Out;

static void put(Out *o, uint8_t b) {
    if (o->len == o->cap) {
        size_t cap = o->cap ? o->cap * 2 : 65536;
        uint8_t *more = realloc(o->data, cap);
        if (!more) { o->full = true; return; }
        o->data = more, o->cap = cap;
    }
    o->data[o->len++] = b;
}
static void put32(Out *o, uint32_t v) { for (int i = 24; i >= 0; i -= 8) put(o, (uint8_t)(v >> i)); }

static void bits(Out *o, uint32_t v, int n) {
    o->bits |= (uint64_t)v << o->held, o->held += n;
    while (o->held >= 8) put(o, (uint8_t)o->bits), o->bits >>= 8, o->held -= 8;
}
static void code(Out *o, uint32_t v, int n) {
    uint32_t back = 0;
    for (int i = 0; i < n; i++) back |= (v >> i & 1) << (n - 1 - i);
    bits(o, back, n);
}
static void symbol(Out *o, uint32_t s) {
    if (s < 144) code(o, 0x30 + s, 8);
    else if (s < 256) code(o, 0x190 + s - 144, 9);
    else if (s < 280) code(o, s - 256, 7);
    else code(o, 0xc0 + s - 280, 8);
}

// Deflate with its built-in codes. Boards are mostly flat colour, so that is small enough.
static void squeeze(Out *o, const uint8_t *in, size_t n) {
    static const uint16_t lengths[] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258, 259};
    static const uint8_t length_bits[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const uint16_t fars[] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577, 32769};
    uint32_t *seen = calloc(65536, sizeof *seen);
    if (!seen) { o->full = true; return; }
    put(o, 0x78), put(o, 0x01);
    bits(o, 1, 1), bits(o, 1, 2);
    for (size_t i = 0; i < n;) {
        size_t long_ = 0, far = 0;
        if (i + 4 <= n) {
            uint32_t v;
            memcpy(&v, in + i, 4);
            uint32_t h = v * 2654435761u >> 16;
            size_t was = seen[h];
            seen[h] = (uint32_t)i + 1;
            if (was && i - (was - 1) <= 32768) {
                size_t from = was - 1;
                while (long_ < 258 && i + long_ < n && in[from + long_] == in[i + long_]) long_++;
                far = i - from;
            }
        }
        if (long_ < 4) { symbol(o, in[i++]); continue; }
        int l = 28, d = 29;
        while (lengths[l] > long_) l--;
        while (fars[d] > far) d--;
        symbol(o, 257 + (uint32_t)l);
        bits(o, (uint32_t)(long_ - lengths[l]), length_bits[l]);
        code(o, (uint32_t)d, 5);
        bits(o, (uint32_t)(far - fars[d]), d < 2 ? 0 : d / 2 - 1);
        i += long_;
    }
    symbol(o, 256);
    if (o->held) bits(o, 0, 8 - o->held);
    free(seen);
    uint32_t a = 1, b = 0;
    // As many as fit before a number overflows, and then one division for all of them.
    for (size_t i = 0; i < n;) {
        size_t stop = n - i > 5552 ? i + 5552 : n;
        for (; i < stop; i++) a += in[i], b += a;
        a %= 65521, b %= 65521;
    }
    put32(o, b << 16 | a);
}

static void chunk(Out *o, const char *name, const uint8_t *data, size_t n) {
    put32(o, (uint32_t)n);
    size_t from = o->len;
    for (int i = 0; i < 4; i++) put(o, (uint8_t)name[i]);
    for (size_t i = 0; i < n; i++) put(o, data[i]);
    put32(o, o->full ? 0 : crc32_more(0, o->data + from, o->len - from));
}

static bool png(Canvas *c) {
    size_t line = (size_t)c->w * 3 + 1, n = line * (size_t)c->h;
    uint8_t *raw = malloc(n);
    if (!raw) return false;
    for (int y = 0; y < c->h; y++) {
        uint8_t *to = raw + (size_t)y * line;
        const uint8_t *row = c->rgb + (size_t)y * (line - 1);
        // Each row as what differs from the one above it.
        to[0] = 2;
        for (size_t x = 0; x < line - 1; x++) to[x + 1] = (uint8_t)(row[x] - (y ? row[x - (line - 1)] : 0));
    }
    Out body = {0}, o = {0};
    squeeze(&body, raw, n);
    free(raw);
    static const uint8_t sign[] = {137, 'P', 'N', 'G', 13, 10, 26, 10};
    for (size_t i = 0; i < sizeof sign; i++) put(&o, sign[i]);
    uint8_t head[13] = {0, 0, (uint8_t)(c->w >> 8), (uint8_t)c->w, 0, 0, (uint8_t)(c->h >> 8), (uint8_t)c->h, 8, 2, 0, 0, 0};
    chunk(&o, "IHDR", head, sizeof head);
    chunk(&o, "IDAT", body.data, body.len);
    chunk(&o, "IEND", NULL, 0);
    bool good = !body.full && !o.full;
    free(body.data);
    if (!good) { free(o.data); return false; }
    free(made);
    made = o.data, made_len = o.len;
    return true;
}

// ---- What Blood sends ----

typedef struct { const uint8_t *at, *end; bool bad; } In;

static uint32_t next32(In *in) {
    if (in->end - in->at < 4) { in->bad = true, in->at = in->end; return 0; }
    uint32_t v = (uint32_t)in->at[0] | (uint32_t)in->at[1] << 8 | (uint32_t)in->at[2] << 16 | (uint32_t)in->at[3] << 24;
    in->at += 4;
    return v;
}
// Places come as hundredths of a point.
static float next(In *in) { return (float)(int32_t)next32(in) / 100; }

static Face *face(uint32_t weight, const char *folder) {
    static const char *names[FACES] = {"IBMPlexSans-Regular.ttf", "IBMPlexSans-Medium.ttf", "IBMPlexSans-SemiBold.ttf", "IBMPlexMono-Regular.ttf"};
    Face *f = &faces[weight < FACES ? weight : 0];
    if (!f->data) face_from(f, folder, names[weight < FACES ? weight : 0]);
    return f->data ? f : NULL;
}

// Draws. Gives the length of the PNG, which `bql_picture_take` then hands over, or below zero when it cannot.
int64_t bql_picture(const uint8_t *data, size_t len, const uint8_t *fonts, size_t fonts_len) {
    char folder[4096];
    if (fonts_len >= sizeof folder) return -1;
    memcpy(folder, fonts, fonts_len);
    folder[fonts_len] = 0;
    In in = {data, data + len, false};
    Canvas c = {.w = 0};
    float w = next(&in), h = next(&in);
    c.scale = next(&in);
    uint32_t bg = next32(&in);
    if (!(w > 0) || !(h > 0) || !(c.scale > 0)) return -1;
    float pw = ceilf(w * c.scale), ph = ceilf(h * c.scale);
    if (pw > MOST_SIDE || ph > MOST_SIDE || pw * ph > MOST_PIXELS) return -2;
    c.w = (int)pw, c.h = (int)ph;
    c.clip[2] = c.w, c.clip[3] = c.h;
    c.rgb = malloc((size_t)c.w * (size_t)c.h * 3);
    c.cover = calloc((size_t)(c.w + 2) * (size_t)c.h, sizeof *c.cover);
    c.touched = malloc((size_t)c.h * sizeof *c.touched);
    int64_t out = -1;
    float *p = NULL;
    size_t room = 0;
    pthread_mutex_lock(&one_at_a_time);
    if (!c.rgb || !c.cover || !c.touched) goto end;
    for (int y = 0; y < c.h; y++) c.touched[y] = untouched;
    for (size_t i = 0; i < (size_t)c.w * (size_t)c.h; i++) c.rgb[i * 3] = (uint8_t)(bg >> 16), c.rgb[i * 3 + 1] = (uint8_t)(bg >> 8), c.rgb[i * 3 + 2] = (uint8_t)bg;
    const float k = c.scale;
    while (in.at < in.end && !in.bad) {
        uint32_t what = next32(&in);
        start(&c);
        if (what == 0) {
            float x = next(&in) * k, y = next(&in) * k, tw = next(&in) * k, th = next(&in) * k;
            c.left = x, c.top = y;
            c.clip[0] = (int)fmaxf(floorf(x), 0), c.clip[1] = (int)fmaxf(floorf(y), 0);
            c.clip[2] = (int)fminf(ceilf(x + tw), (float)c.w), c.clip[3] = (int)fminf(ceilf(y + th), (float)c.h);
        } else if (what == 1) {
            float x = next(&in) * k + c.left, y = next(&in) * k + c.top, bw = next(&in) * k, bh = next(&in) * k, r = next(&in) * k;
            uint32_t has = next32(&in), inside = next32(&in), border = next32(&in);
            float thick = next(&in) * k;
            if (has & 1) rounded(&c, x, y, bw, bh, r, false), fill(&c, inside);
            if (has & 2) {
                start(&c);
                rounded(&c, x, y, bw, bh, r, false);
                rounded(&c, x + thick, y + thick, bw - thick * 2, bh - thick * 2, r - thick, true);
                fill(&c, border);
            }
        } else if (what == 2 || what == 3) {
            uint32_t color = next32(&in);
            float thick = next(&in) * k;
            uint32_t dash = next32(&in), n = next32(&in);
            if ((size_t)n > (size_t)(in.end - in.at) / 8) { in.bad = true; break; }
            if ((size_t)n * 2 > room) {
                float *more = realloc(p, (size_t)n * 2 * sizeof *p);
                if (!more) goto end;
                p = more, room = (size_t)n * 2;
            }
            for (uint32_t i = 0; i < n; i++) p[i * 2] = next(&in) * k + c.left, p[i * 2 + 1] = next(&in) * k + c.top;
            if (what == 2) stroke(&c, p, n, thick / 2, dash != 0);
            else for (uint32_t i = 0; i < n; i++) { uint32_t j = (i + 1) % n; edge(&c, p[i * 2], p[i * 2 + 1], p[j * 2], p[j * 2 + 1]); }
            fill(&c, color);
        } else if (what == 4) {
            float x = next(&in) * k + c.left, y = next(&in) * k + c.top, r = next(&in) * k;
            dot(&c, x, y, r);
            fill(&c, next32(&in));
        } else if (what == 5) {
            float x = next(&in) * k + c.left, y = next(&in) * k + c.top, size = next(&in) * k;
            uint32_t weight = next32(&in), color = next32(&in), n = next32(&in);
            if ((size_t)n > (size_t)(in.end - in.at)) { in.bad = true; break; }
            const Face *f = face(weight, folder);
            // Without its fonts a picture would say nothing.
            if (!f) { out = -3; goto end; }
            words(&c, f, in.at, n, x, y + size * 0.35f, size, color);
            in.at += n;
        } else in.bad = true;
    }
    if (!in.bad && png(&c)) out = (int64_t)made_len;
end:
    pthread_mutex_unlock(&one_at_a_time);
    free(p), free(c.rgb), free(c.cover), free(c.touched);
    return out;
}

int64_t bql_picture_take(uint8_t *out, size_t cap) {
    pthread_mutex_lock(&one_at_a_time);
    int64_t n = made && made_len <= cap ? (int64_t)made_len : -1;
    if (n > 0) memcpy(out, made, made_len);
    free(made);
    made = NULL, made_len = 0;
    pthread_mutex_unlock(&one_at_a_time);
    return n;
}

// ---- PDF ----
//
// The same marks as real shapes and real letters, so a page is sharp in print and its words can be found and
// copied. Each font goes along with only the letters that are used.

static void say(Out *o, const char *how, ...) {
    char line[256];
    va_list rest;
    va_start(rest, how);
    int n = vsnprintf(line, sizeof line, how, rest);
    va_end(rest);
    for (int i = 0; i < n && i < (int)sizeof line - 1; i++) put(o, (uint8_t)line[i]);
}

static void ink(Out *o, uint32_t color, const char *how) {
    say(o, "%.3f %.3f %.3f %s\n", (double)(color >> 16 & 255) / 255, (double)(color >> 8 & 255) / 255, (double)(color & 255) / 255, how);
}

static void box(Out *o, float x, float y, float w, float h, float r) {
    r = fmaxf(0, fminf(r, fminf(w, h) / 2));
    if (r < 0.01f) { say(o, "%.2f %.2f %.2f %.2f re\n", (double)x, (double)y, (double)w, (double)h); return; }
    const double l = x, t = y, e = x + w, b = y + h, c = r, d = r * 0.44772f;
    say(o, "%.2f %.2f m %.2f %.2f l %.2f %.2f %.2f %.2f %.2f %.2f c\n", l + c, t, e - c, t, e - d, t, e, t + d, e, t + c);
    say(o, "%.2f %.2f l %.2f %.2f %.2f %.2f %.2f %.2f c\n", e, b - c, e, b - d, e - d, b, e - c, b);
    say(o, "%.2f %.2f l %.2f %.2f %.2f %.2f %.2f %.2f c\n", l + c, b, l + d, b, l, b - d, l, b - c);
    say(o, "%.2f %.2f l %.2f %.2f %.2f %.2f %.2f %.2f c h\n", l, t + c, l, t + d, l + d, t, l + c, t);
}

// Which letters of a font a paper uses, by glyph. 0 is none, and a part of another letter is 1.
typedef struct { uint32_t *letter; } Used;

static size_t glyph_place(const Face *f, uint32_t g, size_t *len) {
    size_t a = f->long_loca ? u32(f, (size_t)f->loca + g * 4) : (size_t)u16(f, (size_t)f->loca + g * 2) * 2;
    size_t b = f->long_loca ? u32(f, (size_t)f->loca + g * 4 + 4) : (size_t)u16(f, (size_t)f->loca + g * 2 + 2) * 2;
    a += f->glyf, b += f->glyf;
    *len = b > a && b <= f->len ? b - a : 0;
    return a;
}

// Letters such as é are made of others, which have to come along.
static void with_parts(const Face *f, Used *u, uint32_t g, int deep) {
    if (g >= f->glyphs || deep > 6) return;
    if (!u->letter[g]) u->letter[g] = 1;
    size_t len, at = glyph_place(f, g, &len);
    if (len < 12 || s16(f, at) >= 0) return;
    for (size_t p = at + 10; p + 4 <= at + len;) {
        uint32_t flags = u16(f, p);
        with_parts(f, u, u16(f, p + 2), deep + 1);
        p += 4 + (flags & 1 ? 4 : 2) + (flags & 8 ? 2 : flags & 64 ? 4 : flags & 128 ? 8 : 0);
        if (!(flags & 32)) break;
    }
}

static void put16(Out *o, uint32_t v) { put(o, (uint8_t)(v >> 8)), put(o, (uint8_t)v); }

static void font_file(Out *o, const Face *f, Used *u) {
    static const char *names[] = {"cvt ", "fpgm", "glyf", "head", "hhea", "hmtx", "loca", "maxp", "prep"};
    Out part[9] = {0};
    for (int k = 0; k < 9; k++) {
        if (k == 2 || k == 6) continue;
        for (uint32_t i = 0; i < u16(f, 4); i++) {
            size_t at = 12 + (size_t)i * 16;
            if (at + 16 > f->len || memcmp(f->data + at, names[k], 4)) continue;
            size_t from = u32(f, at + 8), len = u32(f, at + 12);
            for (size_t b = 0; b < len && from + b < f->len; b++) put(&part[k], f->data[from + b]);
        }
    }
    for (uint32_t g = 0; g <= f->glyphs; g++) {
        put32(&part[6], (uint32_t)part[2].len);
        if (g == f->glyphs || (g && !u->letter[g])) continue;
        size_t len, at = glyph_place(f, g, &len);
        for (size_t b = 0; b < len; b++) put(&part[2], f->data[at + b]);
        while (part[2].len % 4) put(&part[2], 0);
    }
    if (part[3].len >= 54) part[3].data[50] = 0, part[3].data[51] = 1, memset(part[3].data + 8, 0, 4);
    uint32_t count = 0;
    for (int k = 0; k < 9; k++) if (part[k].len) count++;
    put32(o, 0x00010000), put16(o, count), put16(o, 128), put16(o, 3), put16(o, count * 16 - 128);
    size_t at = 12 + (size_t)count * 16;
    for (int k = 0; k < 9; k++) {
        if (!part[k].len) continue;
        uint32_t sum = 0;
        size_t len = part[k].len;
        while (part[k].len % 4) put(&part[k], 0);
        for (size_t b = 0; !part[k].full && b + 3 < part[k].len; b += 4) sum += (uint32_t)part[k].data[b] << 24 | (uint32_t)part[k].data[b + 1] << 16 | (uint32_t)part[k].data[b + 2] << 8 | part[k].data[b + 3];
        for (int i = 0; i < 4; i++) put(o, (uint8_t)names[k][i]);
        put32(o, sum), put32(o, (uint32_t)at), put32(o, (uint32_t)len);
        at += part[k].len;
    }
    for (int k = 0; k < 9; k++) {
        for (size_t b = 0; b < part[k].len; b++) put(o, part[k].data[b]);
        if (part[k].full) o->full = true;
        free(part[k].data);
    }
}

enum { MOST_OBJECTS = 2100, MOST_PAGES = 1000 };
typedef struct { Out o; size_t at[MOST_OBJECTS]; int count; } Paper;

static int object(Paper *p, int n) {
    if (!n) n = ++p->count;
    if (n < MOST_OBJECTS) p->at[n] = p->o.len;
    say(&p->o, "%d 0 obj\n", n);
    return n;
}

static int stream(Paper *p, const Out *what, const char *more) {
    Out small = {0};
    squeeze(&small, what->data, what->len);
    int n = object(p, 0);
    say(&p->o, "<< /Length %zu /Filter /FlateDecode %s >>\nstream\n", small.len, more);
    for (size_t i = 0; i < small.len; i++) put(&p->o, small.data[i]);
    say(&p->o, "\nendstream\nendobj\n");
    if (small.full || what->full) p->o.full = true;
    free(small.data);
    return n;
}

static void page_words(Out *o, const Face *f, Used *u, uint32_t weight, const uint8_t *s, size_t n, float x, float y, float size, uint32_t color) {
    ink(o, color, "rg");
    bool open = false;
    for (size_t i = 0; i < n;) {
        uint32_t letter = letter_at(s, n, &i), g = glyph_of(f, letter < ' ' ? ' ' : letter);
        if (!g) {
            if (open) say(o, "> Tj ET\n"), open = false;
            box(o, x + size * 0.11f, y - size * 0.65f, size * 0.36f, size * 0.62f, 0);
            ink(o, color, "RG");
            say(o, "%.2f w S\n", (double)size * 0.06);
            x += 0.58f * size;
            continue;
        }
        if (!open) say(o, "BT /F%u %.2f Tf 1 0 0 -1 %.2f %.2f Tm <", weight, (double)size, (double)x, (double)y), open = true;
        say(o, "%04X", g);
        if (u->letter[g] < 2) u->letter[g] = letter < ' ' ? ' ' : letter;
        x += advance(f, g) * size;
    }
    if (open) say(o, "> Tj ET\n");
}

// Makes a PDF. The length comes back as with a picture. Besides the marks there are 6, which begins another
// page, and 7, which names the whole paper.
int64_t bql_paper(const uint8_t *data, size_t len, const uint8_t *fonts, size_t fonts_len) {
    char folder[4096];
    if (fonts_len >= sizeof folder) return -1;
    memcpy(folder, fonts, fonts_len);
    folder[fonts_len] = 0;
    In in = {data, data + len, false};
    const float w = next(&in), h = next(&in), k = next(&in);
    const uint32_t bg = next32(&in);
    if (!(w > 0) || !(h > 0) || !(k > 0)) return -1;
    int64_t out = -1;
    Paper *p = calloc(1, sizeof *p);
    int *pages = calloc(MOST_PAGES, sizeof *pages), count = 0;
    Used used[FACES] = {0};
    Out page = {0}, name = {0};
    if (!p || !pages) { free(p), free(pages); return -1; }
    pthread_mutex_lock(&one_at_a_time);
    say(&p->o, "%%PDF-1.7\n%%\xc3\xa4\xc3\xb6\n");
    p->count = 3 + FACES;
    bool inside = false, more = true;
    say(&page, "%.4f 0 0 %.4f 0 %.2f cm 1 J 1 j\n", (double)k, (double)-k, (double)(h * k));
    ink(&page, bg, "rg"), say(&page, "0 0 %.2f %.2f re f\n", (double)w, (double)h);
    float left = 0, top = 0;
    while (more && !in.bad) {
        more = in.at < in.end;
        uint32_t what = more ? next32(&in) : 6;
        if (what == 6) {
            if (inside) say(&page, "Q\n"), inside = false;
            if (count == MOST_PAGES) { out = -2; goto end; }
            pages[count++] = stream(p, &page, "");
            page.len = 0;
            say(&page, "%.4f 0 0 %.4f 0 %.2f cm 1 J 1 j\n", (double)k, (double)-k, (double)(h * k));
            ink(&page, bg, "rg"), say(&page, "0 0 %.2f %.2f re f\n", (double)w, (double)h);
        } else if (what == 7) {
            uint32_t n = next32(&in);
            if ((size_t)n > (size_t)(in.end - in.at)) { in.bad = true; break; }
            for (size_t i = 0; i < n;) {
                uint32_t letter = letter_at(in.at, n, &i);
                if (letter > 0xffff) letter -= 0x10000, say(&name, "%04X%04X", 0xd800 + (letter >> 10), 0xdc00 + (letter & 1023));
                else say(&name, "%04X", letter);
            }
            in.at += n;
        } else if (what == 0) {
            left = next(&in), top = next(&in);
            float tw = next(&in), th = next(&in);
            if (inside) say(&page, "Q\n");
            say(&page, "q %.2f %.2f %.2f %.2f re W n\n", (double)left, (double)top, (double)tw, (double)th);
            inside = true;
        } else if (what == 1) {
            float x = next(&in) + left, y = next(&in) + top, bw = next(&in), bh = next(&in), r = next(&in);
            uint32_t has = next32(&in), fills = next32(&in), border = next32(&in);
            float thick = next(&in);
            if (bw <= 0 || bh <= 0) continue;
            if (has & 1) ink(&page, fills, "rg"), box(&page, x, y, bw, bh, r), say(&page, "f\n");
            if (has & 2) ink(&page, border, "RG"), say(&page, "%.2f w\n", (double)thick), box(&page, x + thick / 2, y + thick / 2, bw - thick, bh - thick, r - thick / 2), say(&page, "S\n");
        } else if (what == 2 || what == 3) {
            uint32_t color = next32(&in);
            float thick = next(&in);
            uint32_t dash = next32(&in), n = next32(&in);
            if ((size_t)n > (size_t)(in.end - in.at) / 8) { in.bad = true; break; }
            ink(&page, color, what == 2 ? "RG" : "rg");
            if (what == 2) say(&page, "%.2f w %s d %s J\n", (double)thick, dash ? "[6 4] 0" : "[] 0", "0");
            for (uint32_t i = 0; i < n; i++) {
                float x = next(&in) + left, y = next(&in) + top;
                say(&page, "%.2f %.2f %s\n", (double)x, (double)y, i ? "l" : "m");
            }
            if (n) say(&page, what == 2 ? "S [] 0 d\n" : "h f\n");
        } else if (what == 4) {
            float x = next(&in) + left, y = next(&in) + top, r = next(&in);
            ink(&page, next32(&in), "rg"), box(&page, x - r, y - r, r * 2, r * 2, r), say(&page, "f\n");
        } else if (what == 5) {
            float x = next(&in) + left, y = next(&in) + top, size = next(&in);
            uint32_t weight = next32(&in), color = next32(&in), n = next32(&in);
            if ((size_t)n > (size_t)(in.end - in.at)) { in.bad = true; break; }
            if (weight >= FACES) weight = 0;
            const Face *f = face(weight, folder);
            if (!f) { out = -3; goto end; }
            if (!used[weight].letter && !(used[weight].letter = calloc(f->glyphs + 1, sizeof(uint32_t)))) goto end;
            page_words(&page, f, &used[weight], weight, in.at, n, x, y + size * 0.35f, size, color);
            in.at += n;
        } else in.bad = true;
    }
    if (in.bad) goto end;
    static const char *names[FACES] = {"IBMPlexSans", "IBMPlexSans-Medm", "IBMPlexSans-SmBld", "IBMPlexMono"};
    for (int i = 0; i < FACES; i++) {
        Used *u = &used[i];
        if (!u->letter) continue;
        const Face *f = face((uint32_t)i, folder);
        for (uint32_t g = 0; g < f->glyphs; g++) if (u->letter[g] > 1) with_parts(f, u, g, 0);
        Out file = {0}, map = {0};
        font_file(&file, f, u);
        char size[48];
        snprintf(size, sizeof size, "/Length1 %zu", file.len);
        int holds = stream(p, &file, size);
        say(&map, "/CIDInit /ProcSet findresource begin 12 dict begin begincmap /CMapName /Letters def /CMapType 2 def\n1 begincodespacerange <0000> <FFFF> endcodespacerange\n");
        for (uint32_t g = 0; g < f->glyphs; g++) if (u->letter[g] > 1) say(&map, "1 beginbfchar <%04X> <%04X> endbfchar\n", g, u->letter[g]);
        say(&map, "endcmap CMapName currentdict /CMap defineresource pop end end\n");
        int reads = stream(p, &map, "");
        int looks = object(p, 0);
        say(&p->o, "<< /Type /FontDescriptor /FontName /BLOODQ+%s /Flags %d /FontBBox [-200 -300 1300 1100] /ItalicAngle 0 /Ascent 1025 /Descent -275 /CapHeight 698 /StemV %d /FontFile2 %d 0 R >>\nendobj\n", names[i], i == 3 ? 5 : 4, 80 + i % 3 * 20, holds);
        int below = object(p, 0);
        say(&p->o, "<< /Type /Font /Subtype /CIDFontType2 /BaseFont /BLOODQ+%s /CIDSystemInfo << /Registry (Adobe) /Ordering (Identity) /Supplement 0 >> /CIDToGIDMap /Identity /FontDescriptor %d 0 R /DW 600 /W [", names[i], looks);
        for (uint32_t g = 0; g < f->glyphs; g++) if (u->letter[g] > 1) say(&p->o, "%u [%.1f] ", g, (double)advance(f, g) * 1000);
        say(&p->o, "] >>\nendobj\n");
        object(p, 4 + i);
        say(&p->o, "<< /Type /Font /Subtype /Type0 /BaseFont /BLOODQ+%s /Encoding /Identity-H /DescendantFonts [%d 0 R] /ToUnicode %d 0 R >>\nendobj\n", names[i], below, reads);
        if (file.full || map.full) p->o.full = true;
        free(file.data), free(map.data);
    }
    int first = p->count + 1;
    for (int i = 0; i < count; i++) {
        object(p, 0);
        say(&p->o, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 %.2f %.2f] /Contents %d 0 R /Resources << /Font <<", (double)(w * k), (double)(h * k), pages[i]);
        for (int j = 0; j < FACES; j++) if (used[j].letter) say(&p->o, " /F%d %d 0 R", j, 4 + j);
        say(&p->o, " >> >> >>\nendobj\n");
    }
    object(p, 1), say(&p->o, "<< /Type /Catalog /Pages 2 0 R /ViewerPreferences << /DisplayDocTitle true >> >>\nendobj\n");
    object(p, 2), say(&p->o, "<< /Type /Pages /Count %d /Kids [", count);
    for (int i = 0; i < count; i++) say(&p->o, "%d 0 R ", first + i);
    say(&p->o, "] >>\nendobj\n");
    object(p, 3), say(&p->o, "<< /Producer (BloodQL) /Title <FEFF");
    for (size_t i = 0; i < name.len; i++) put(&p->o, name.data[i]);
    say(&p->o, "> >>\nendobj\n");
    if (p->count >= MOST_OBJECTS) { out = -2; goto end; }
    size_t list = p->o.len;
    say(&p->o, "xref\n0 %d\n0000000000 65535 f \n", p->count + 1);
    for (int i = 1; i <= p->count; i++) say(&p->o, p->at[i] ? "%010zu 00000 n \n" : "%010zu 65535 f \n", p->at[i]);
    say(&p->o, "trailer\n<< /Size %d /Root 1 0 R /Info 3 0 R >>\nstartxref\n%zu\n%%%%EOF\n", p->count + 1, list);
    if (p->o.full || name.full) goto end;
    free(made);
    made = p->o.data, made_len = p->o.len, out = (int64_t)made_len;
    p->o.data = NULL;
end:
    pthread_mutex_unlock(&one_at_a_time);
    for (int i = 0; i < FACES; i++) free(used[i].letter);
    free(page.data), free(name.data), free(p->o.data), free(p), free(pages);
    return out;
}
