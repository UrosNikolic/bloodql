// Finds out what the values of a file are, however they were written down.
#include "read.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static bool few(const char **p, const char *end, int least, int most, int *out) {
    int n = 0, v = 0;
    while (*p < end && n < most && isdigit((unsigned char)**p)) { v = v * 10 + **p - '0'; (*p)++; n++; }
    *out = v;
    return n >= least;
}

bool read_when(const char *p, size_t n, int order, int *kind, char *out) {
    const char *end = p + n;
    while (p < end && *p == ' ') p++;
    while (p < end && end[-1] == ' ') end--;
    // Most values are none, and that shows right away.
    if (end - p < 6 || end - p > 40 || !isdigit((unsigned char)*p)) return false;
    int y, m, d;
    const char *from = p;
    if (order == ORDER_YEAR) {
        if (!few(&p, end, 4, 4, &y) || p >= end) return false;
        char apart = *p;
        if ((apart != '-' && apart != '/' && apart != '.') || (p++, !few(&p, end, 1, 2, &m)) || p >= end || *p++ != apart || !few(&p, end, 1, 2, &d)) return false;
    } else {
        int a, b;
        if (!few(&p, end, 1, 2, &a) || p >= end) return false;
        char apart = *p;
        if ((apart != '-' && apart != '/' && apart != '.') || (p++, !few(&p, end, 1, 2, &b)) || p >= end || *p++ != apart) return false;
        from = p;
        if (!few(&p, end, 2, 4, &y) || p - from == 3) return false;
        if (p - from == 2) y += y < 70 ? 2000 : 1900;
        d = order == ORDER_DAY ? a : b;
        m = order == ORDER_DAY ? b : a;
    }
    char day[40];
    int64_t days;
    size_t used;
    if (y > 9999 || m > 99 || d > 99) return false;
    snprintf(day, sizeof day, "%04d-%02d-%02d", y, m, d);
    if (!read_date(day, 10, &days, &used)) return false;
    memcpy(out, day, 11);
    *kind = KIND_DATE;
    if (p == end) return true;
    if (*p != ' ' && *p != 'T') return false;
    while (p < end && (*p == ' ' || *p == 'T')) p++;
    int h, min, s = 0;
    char part[16] = "";
    if (!few(&p, end, 1, 2, &h) || p >= end || *p++ != ':' || !few(&p, end, 2, 2, &min)) return false;
    if (p < end && *p == ':') {
        p++;
        if (!few(&p, end, 2, 2, &s)) return false;
        if (p < end && (*p == '.' || *p == ',')) {
            size_t k = 1;
            part[0] = '.';
            for (p++; p < end && isdigit((unsigned char)*p); p++) if (k < 10) part[k++] = *p;
            part[k] = 0;
            if (k == 1) return false;
        }
    }
    const char *q = p;
    while (q < end && *q == ' ') q++;
    if (end - q >= 2 && (q[1] | 32) == 'm' && ((q[0] | 32) == 'a' || (q[0] | 32) == 'p')) {
        if (h < 1 || h > 12) return false;
        h = h % 12 + ((q[0] | 32) == 'p' ? 12 : 0);
        p = q + 2;
        for (q = p; q < end && *q == ' ';) q++;
    }
    if (h > 24 || min > 59 || s > 60 || (h == 24 && (min || s))) return false;
    int n1 = snprintf(out + 10, 30, " %02d:%02d:%02d%s", h, min, s, part);
    *kind = KIND_STAMP;
    if (q == end) return true;
    *kind = KIND_MOMENT;
    char *zone = out + 10 + n1;
    size_t left = (size_t)(end - q);
    if ((left == 1 && (*q | 32) == 'z') || (left == 3 && (!strncasecmp(q, "utc", 3) || !strncasecmp(q, "gmt", 3)))) { memcpy(zone, "+00:00", 7); return true; }
    if (*q != '+' && *q != '-') return false;
    char sign = *q++;
    int oh, om = 0;
    if (!few(&q, end, 2, 2, &oh)) return false;
    if (q < end && *q == ':') q++;
    if (q < end && !few(&q, end, 2, 2, &om)) return false;
    // Whole seconds in a zone are from long ago, when every town had its own time.
    if (q != end || oh > 15 || om > 59) return false;
    snprintf(zone, 16, "%c%02d:%02d", sign, oh % 100, om % 100);
    return true;
}

// Writes a number the way databases read it, also when it has thousands apart, a comma for a point or a sign for money.
// `out` needs as much room as the value and two more. Zeros in front only pass when `zeros` is set, since a code or a
// phone number has them too.
size_t read_number(const char *p, size_t n, bool comma, bool zeros, char *out) {
    const char *end = p + n;
    while (p < end && *p == ' ') p++;
    while (p < end && end[-1] == ' ') end--;
    if (p == end) return 0;
    size_t k = 0;
    if (!comma && plain_number(p, (size_t)(end - p))) { memcpy(out, p, (size_t)(end - p)); return (size_t)(end - p); }
    bool less = false;
    static const char *const money[] = { "$", "\xE2\x82\xAC", "\xC2\xA3", "\xC2\xA5" };
    for (int turn = 0; turn < 2; turn++) {
        if (p < end && (*p == '-' || *p == '+') && !less) { less = *p == '-'; p++; }
        for (size_t i = 0; i < 4; i++) {
            size_t w = strlen(money[i]);
            if ((size_t)(end - p) > w && !memcmp(p, money[i], w)) { p += w; while (p < end && *p == ' ') p++; }
            if ((size_t)(end - p) > w && !memcmp(end - w, money[i], w)) { end -= w; while (p < end && end[-1] == ' ') end--; }
        }
    }
    char point = comma ? ',' : '.', apart = comma ? '.' : ',';
    if (less) out[k++] = '-';
    size_t begun = k;
    int since = -1, whole = 0;
    for (; p < end && *p != point && (*p | 32) != 'e'; p++) {
        if (*p == apart) { if (whole == 0 || whole > 3 * (since >= 0 ? 1000 : 1) || (since >= 0 && since != 3)) return 0; since = 0; continue; }
        if (!isdigit((unsigned char)*p)) return 0;
        out[k++] = *p;
        whole++;
        if (since >= 0) since++;
    }
    if (since >= 0 && since != 3) return 0;
    if (whole == 0) out[k++] = '0';
    if (whole > 1 && out[begun] == '0') {
        if (!zeros) return 0;
        size_t skip = 0;
        while (skip + 1 < k - begun && out[begun + skip] == '0') skip++;
        memmove(out + begun, out + begun + skip, k - begun - skip);
        k -= skip;
    }
    if (p < end && *p == point) {
        const char *from = ++p;
        out[k++] = '.';
        while (p < end && isdigit((unsigned char)*p)) out[k++] = *p++;
        if (p == from) { if (whole == 0) return 0; k--; }
    }
    if (p < end && (*p | 32) == 'e' && whole) while (p < end && k < n + 2) out[k++] = *p++;
    return p == end && plain_number(out, k) ? k : 0;
}

// 1 for true, 0 for false, and -1 for anything else.
int read_truth(const char *p, size_t n, bool numbers) {
    while (n && *p == ' ') { p++; n--; }
    while (n && p[n - 1] == ' ') n--;
    static const char *const words[] = { "false", "true", "no", "yes", "f", "t", "n", "y", "off", "on" };
    for (int i = 0; i < 10; i++) if (strlen(words[i]) == n && !strncasecmp(p, words[i], n)) return i & 1;
    return numbers && n == 1 && (*p == '0' || *p == '1') ? *p - '0' : -1;
}

bool is_uuid(const char *p, size_t n) {
    if (n != 36) return false;
    for (size_t i = 0; i < 36; i++) if (i == 8 || i == 13 || i == 18 || i == 23 ? p[i] != '-' : !isxdigit((unsigned char)p[i])) return false;
    return true;
}

static uint64_t mixed(const char *p, size_t n) {
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < n; i++) h = (h ^ (uint8_t)p[i]) * 1099511628211ull;
    h ^= h >> 32;
    return h ? h : 1;
}

static bool put(uint64_t *seen, size_t slots, uint64_t h) {
    for (size_t i = h & (slots - 1);; i = (i + 1) & (slots - 1)) { if (!seen[i]) { seen[i] = h; return true; } if (seen[i] == h) return false; }
}

void guess_add(Guess *g, const Source *s, uint32_t column) {
    if (column >= s->count || s->cells[column].null) { g->nulls++; g->twins = true; return; }
    const Cell *c = &s->cells[column];
    g->values++;
    if (c->len > g->longest) g->longest = c->len;
    if (column == 0 || strcasecmp(s->names[column], "id") == 0) {
        if (!g->twins && (g->values + 1) * 2 > g->slots) {
            size_t slots = g->slots ? g->slots * 2 : 1024;
            uint64_t *seen = calloc(slots, sizeof *seen);
            if (!seen) abort();
            for (size_t i = 0; i < g->slots; i++) if (g->seen[i]) put(seen, slots, g->seen[i]);
            free(g->seen);
            g->seen = seen;
            g->slots = slots;
        }
        if (!g->twins) g->twins = !put(g->seen, g->slots, mixed(c->data, c->len));
    } else g->twins = true;
    bool json = s->form == FORM_JSON || s->form == FORM_LINES;
    if (json && c->raw && (*c->data == '{' || *c->data == '[')) {
        g->json++;
        // A list of plain values can be a list in the database too.
        g->list += *c->data == '[' && !memchr(c->data, '{', c->len) && !memchr(c->data + 1, '[', c->len - 1);
        return;
    }
    // What stood in quotes in JSON is a text there, even when it has only digits.
    if (!json || c->raw) {
        char small[80];
        if (c->len < 64) {
            size_t n = read_number(c->data, c->len, s->comma, false, small);
            if (n) {
                const char *point = memchr(small, '.', n), *power = memchr(small, 'e', n) ? memchr(small, 'e', n) : memchr(small, 'E', n);
                int digits = (int)(point ? point - small : power ? power - small : (ptrdiff_t)n) - (*small == '-'), scale = point ? (int)((power ? power : small + n) - point) - 1 : 0;
                if (power) g->real++;
                else {
                    if (digits > g->digits) g->digits = digits;
                    if (scale > g->scale) g->scale = scale;
                    if (scale >= 13) {
                        // Zeros at the end say nothing, and no number a program works with has more than 17 digits.
                        int short_scale = scale, said = 0;
                        while (short_scale && small[n - 1 - (size_t)(scale - short_scale)] == '0') short_scale--;
                        for (const char *d = small; d < small + n - (scale - short_scale); d++) said += isdigit((unsigned char)*d) && (said || *d != '0');
                        if (said > 17) g->fine = true;
                        scale = short_scale;
                    }
                    if (scale > g->said) g->said = scale;
                    if (point) g->exact++; else g->whole++;
                }
                return;
            }
        } else if (plain_number(c->data, c->len) && !memchr(c->data, '.', c->len)) { g->whole++; if ((int)c->len > g->digits) g->digits = (int)c->len; return; }
        if (c->len <= 5 && read_truth(c->data, c->len, false) >= 0) { g->truth++; return; }
        static const char *const words[] = { "nan", "inf", "-inf", "infinity", "-infinity" };
        for (int i = 0; i < 5; i++) if (strlen(words[i]) == c->len && !strncasecmp(words[i], c->data, c->len)) { g->real++; return; }
    }
    int kind;
    char out[48];
    for (int order = 0; order < 3; order++) if (read_when(c->data, c->len, order, &kind, out)) {
        if (kind == KIND_DATE) g->dates[order]++; else if (kind == KIND_STAMP) g->stamps[order]++; else g->moments[order]++;
        // With slashes the month comes first more often, and with points the day does.
        if (order && memchr(c->data, '/', c->len)) g->zeros = true;
    }
    if (is_uuid(c->data, c->len)) g->uuid++;
    else if (c->len > 1 && (*c->data == '{' || *c->data == '[') && is_json(c->data, c->len)) g->json++;
}

void guess_word(const Guess *g, char *out, size_t room, uint64_t *misfits) {
    uint64_t need = g->values < 20 ? g->values : g->values - g->values / 20;
    *misfits = 0;
    snprintf(out, room, "text");
    if (g->values == 0) return;
#define FITS(count) ((count) >= need && (*misfits = g->values - (count), true))
    if (FITS(g->truth)) { snprintf(out, room, "bool"); return; }
    if (FITS(g->whole)) { if (g->digits > 18) snprintf(out, room, "exact %d 0", g->digits); else snprintf(out, room, "whole"); return; }
    // So many digits after the point come from a number that a program worked out. Exactly 18 is how money on a chain is written.
    int scale = g->scale < 13 ? g->scale : g->said;
    if (FITS(g->whole + g->exact) && (scale < 13 || scale == 18 || g->fine)) { snprintf(out, room, "exact %d %d", g->digits + scale, scale); return; }
    if (FITS(g->whole + g->exact + g->real)) { snprintf(out, room, "real"); return; }
    static const int slashes[] = { 0, 2, 1 }, points[] = { 0, 1, 2 };
    for (int i = 0; i < 3; i++) {
        int o = g->zeros ? slashes[i] : points[i];
        if (FITS(g->dates[o])) { snprintf(out, room, "date %d", o); return; }
        if (FITS(g->dates[o] + g->stamps[o])) { snprintf(out, room, "stamp %d", o); return; }
        if (FITS(g->dates[o] + g->stamps[o] + g->moments[o])) { snprintf(out, room, "moment %d", o); return; }
    }
    if (FITS(g->uuid)) { snprintf(out, room, "uuid"); return; }
    if (g->list && FITS(g->list)) { snprintf(out, room, "list"); return; }
    if (FITS(g->json)) { snprintf(out, room, "json"); return; }
    *misfits = 0;
#undef FITS
}

void guess_free(Guess *g) { free(g->seen); g->seen = NULL; }
