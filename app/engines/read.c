// Reads CSV, TSV, JSON and JSON lines while they come from the disk, also packed with gzip, and finds out how they are written.
#include "cross.h"
#include "script.h"
#include <ctype.h>
#include <poll.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

// No single row may be longer, so a quote that never ends does not fill the memory.
enum { LONGEST_ROW = 256 << 20 };

bool source_fail(Source *s, const char *why) {
    if (!s->problem) s->problem = copy_text(why);
    return false;
}

void source_room(Source *s, uint32_t n) {
    if (n <= s->room) return;
    uint32_t room = s->room ? s->room : 16;
    while (room < n) room *= 2;
    s->cells = realloc(s->cells, room * sizeof *s->cells);
    if (!s->cells) abort();
    s->room = room;
}

void source_columns(Source *s, uint32_t n) {
    for (uint32_t i = 0; i < s->columns; i++) { free(s->names[i]); free(s->types[i]); }
    s->names = realloc(s->names, (n ? n : 1) * sizeof *s->names);
    s->types = realloc(s->types, (n ? n : 1) * sizeof *s->types);
    if (!s->names || !s->types) abort();
    memset(s->names, 0, (n ? n : 1) * sizeof *s->names);
    memset(s->types, 0, (n ? n : 1) * sizeof *s->types);
    s->columns = n;
    source_room(s, n);
}

void source_name(Source *s, uint32_t i, const char *name, size_t len) {
    while (len && isspace((unsigned char)*name)) { name++; len--; }
    while (len && isspace((unsigned char)name[len - 1])) len--;
    char *out = malloc(len + 24);
    if (!out) abort();
    if (len) { memcpy(out, name, len); out[len] = 0; } else snprintf(out, 24, "column %u", i + 1);
    for (char *p = out; *p; p++) if ((unsigned char)*p < 32) *p = ' ';
    // Two columns of one name could not be told apart, so the later one gets a number.
    size_t end = strlen(out);
    for (int twin = 2;; twin++) {
        bool taken = false;
        for (uint32_t k = 0; k < i; k++) taken |= s->names[k] && strcasecmp(s->names[k], out) == 0;
        if (!taken) break;
        snprintf(out + end, 16, " %d", twin);
    }
    free(s->names[i]);
    s->names[i] = out;
}

bool source_row(Source *s) {
    bool more = s->row(s, s->arg);
    s->odd = NULL;
    if (!more) s->stopped = true;
    return more;
}

void source_free(Source *s) {
    if (!s) return;
    source_columns(s, 0);
    free(s->names);
    free(s->types);
    free(s->cells);
    free(s->path);
    free(s->sheet);
    free(s->sheets);
    free(s->problem);
    free(s->text.data);
    free(s);
}

// How a reader of text takes what came. It returns how much of it is finished with, and `end` says that nothing follows.
typedef struct {
    Source *s;
    // Bytes of a letter that was cut in two.
    uint8_t half[4];
    int halves;
    bool begun;
    size_t from;
    // JSON has more than one way to hold its rows.
    int stage;
    Buf plain;
    size_t *starts;
    uint32_t starts_room;
} Text;

static bool csv_name_row(Source *s) {
    source_columns(s, s->count);
    for (uint32_t i = 0; i < s->count; i++) source_name(s, i, s->cells[i].data, s->cells[i].null ? 0 : s->cells[i].len);
    return true;
}

// One row of a CSV, or NULL when its end has not come yet.
static char *csv_row(Source *s, char *p, char *end, bool last) {
    char apart = s->apart;
    bool quoting = s->form == FORM_CSV || s->form == FORM_TSV;
    uint32_t n = 0;
    uint64_t lines = 0;
    s->odd = NULL;
    for (;;) {
        source_room(s, n + 1);
        Cell *c = &s->cells[n];
        c->raw = false;
        if (quoting && p < end && *p == '"') {
            char *from = ++p;
            bool twice = false;
            for (;;) {
                char *q = memchr(p, '"', (size_t)(end - p));
                if (!q || (q + 1 == end && !last)) {
                    if (!last) return NULL;
                    s->odd = "The quote that begins here is never closed.";
                    q = end;
                }
                if (q + 1 < end && q[1] == '"') { twice = true; p = q + 2; continue; }
                c->data = from;
                c->len = (size_t)(q - from);
                c->null = false;
                p = q < end ? q + 1 : end;
                break;
            }
            for (const char *q = from; (q = memchr(q, '\n', (size_t)(from + c->len - q))); q++) lines++;
            // The row is only changed when it is all here, or it would be changed twice.
            if (twice) c->raw = true;
            char *q = p;
            while (q < end && *q != apart && *q != '\n' && *q != '\r') q++;
            if (q == end && !last) return NULL;
            if (q > p) { for (char *k = p; k < q; k++) if (*k != ' ') s->odd = "Something follows a closed quote."; p = q; }
        } else {
            char *from = p;
            while (p < end && *p != apart && *p != '\n' && *p != '\r') p++;
            if (p == end && !last) return NULL;
            c->data = from;
            c->len = (size_t)(p - from);
            // Nothing at all is no value, and an empty text has quotes.
            c->null = c->len == 0 || (c->len == 2 && from[0] == '\\' && from[1] == 'N');
        }
        n++;
        if (p < end && *p == apart) { p++; continue; }
        break;
    }
    if (p < end && *p == '\r') {
        if (p + 1 == end && !last) return NULL;
        p++;
    }
    if (p < end && *p == '\n') p++;
    for (uint32_t i = 0; i < n; i++) {
        Cell *c = &s->cells[i];
        if (!c->raw) continue;
        c->raw = false;
        char *to = (char *)c->data;
        size_t k = 0;
        for (size_t j = 0; j < c->len; j++) { to[k++] = c->data[j]; if (c->data[j] == '"') j++; }
        c->len = k;
    }
    s->count = n;
    s->at += lines + 1;
    return p;
}

static size_t csv_take(Text *t, char *data, size_t n, bool last) {
    Source *s = t->s;
    char *p = data, *end = data + n;
    while (p < end && !s->stopped && !s->problem) {
        // Lines without anything in them are no rows, unless there is only one column.
        if ((*p == '\n' || *p == '\r') && !(t->begun && s->columns == 1)) { if (*p == '\n') s->at++; p++; continue; }
        s->line = s->at;
        char *next = csv_row(s, p, end, last);
        if (!next) break;
        p = next;
        if (!t->begun) {
            t->begun = true;
            if (!s->bare) { csv_name_row(s); continue; }
            source_columns(s, s->count);
            for (uint32_t i = 0; i < s->count; i++) source_name(s, i, "", 0);
        }
        if (!source_row(s)) break;
    }
    return (size_t)(p - data);
}

void letter_add(Buf *o, uint32_t v) {
    if ((v >= 0xD800 && v < 0xE000) || v > 0x10FFFF) v = 0xFFFD;
    char u[4];
    size_t k = 0;
    if (v < 0x80) u[k++] = (char)v;
    else if (v < 0x800) { u[k++] = (char)(0xC0 | v >> 6); u[k++] = (char)(0x80 | (v & 63)); }
    else if (v < 0x10000) { u[k++] = (char)(0xE0 | v >> 12); u[k++] = (char)(0x80 | (v >> 6 & 63)); u[k++] = (char)(0x80 | (v & 63)); }
    else { u[k++] = (char)(0xF0 | v >> 18); u[k++] = (char)(0x80 | (v >> 12 & 63)); u[k++] = (char)(0x80 | (v >> 6 & 63)); u[k++] = (char)(0x80 | (v & 63)); }
    buf_add(o, u, k);
}

void json_plain(Buf *o, const char *p, size_t n) {
    const char *end = p + n;
    buf_room(o, n);
    while (p < end) {
        const char *q = memchr(p, '\\', (size_t)(end - p));
        if (!q) q = end;
        buf_add(o, p, (size_t)(q - p));
        if ((p = q) == end || ++p == end) break;
        char c = *p++;
        if (c != 'u') { c = c == 'n' ? '\n' : c == 't' ? '\t' : c == 'r' ? '\r' : c == 'b' ? '\b' : c == 'f' ? '\f' : c; buf_add(o, &c, 1); continue; }
        uint32_t v = 0;
        for (int i = 0; i < 4 && p < end; i++, p++) v = v * 16 + (uint32_t)(isdigit((unsigned char)*p) ? *p - '0' : (tolower((unsigned char)*p) - 'a' + 10) & 15);
        if (v >= 0xD800 && v < 0xDC00 && end - p >= 6 && p[0] == '\\' && p[1] == 'u') {
            uint32_t w = 0;
            for (int i = 2; i < 6; i++) w = w * 16 + (uint32_t)(isdigit((unsigned char)p[i]) ? p[i] - '0' : (tolower((unsigned char)p[i]) - 'a' + 10) & 15);
            if (w >= 0xDC00 && w < 0xE000) { v = 0x10000 + ((v - 0xD800) << 10) + (w - 0xDC00); p += 6; }
        }
        letter_add(o, v);
    }
}

static const char *blank(const char *p, const char *end) { while (p < end && isspace((unsigned char)*p)) p++; return p; }

// One value of JSON becomes the cell `at`. Texts are written out after one another in `plain`.
static void json_cell(Text *t, uint32_t at, const char *p, const char *end) {
    Cell *c = &t->s->cells[at];
    c->null = c->raw = false;
    if (*p == '"') {
        t->starts[at] = t->plain.len;
        json_plain(&t->plain, p + 1, (size_t)(end - p) - 2);
        c->data = NULL;
        c->len = t->plain.len - t->starts[at];
        return;
    }
    c->data = p;
    c->len = (size_t)(end - p);
    c->null = c->len == 4 && *p == 'n';
    // A number, true or false, a list or another object, and not a text that looks like one.
    c->raw = true;
}

static void json_room(Text *t, uint32_t n) {
    source_room(t->s, n);
    if (n <= t->starts_room) return;
    t->starts_room = t->s->room;
    t->starts = realloc(t->starts, t->starts_room * sizeof *t->starts);
    if (!t->starts) abort();
}

static bool json_one(Text *t, const char *p, const char *end) {
    Source *s = t->s;
    t->plain.len = 0;
    json_room(t, s->columns + 1);
    for (uint32_t i = 0; i < s->columns; i++) s->cells[i] = (Cell){ "", 0, true, false };
    bool list = *p == '[';
    uint32_t n = 0;
    if (*p == '{' || list) {
        for (p = blank(p + 1, end); p < end && *p != '}' && *p != ']';) {
            uint32_t at = n;
            if (!list) {
                const char *name = p + 1, *stop = json_over(p, end, 0);
                size_t len = (size_t)(stop - p) - 2;
                Buf plain = { 0 };
                if (memchr(name, '\\', len)) { json_plain(&plain, name, len); name = plain.data; len = plain.len; }
                p = blank(blank(stop, end) + 1, end);
                // Names nearly always come in the same order.
                for (uint32_t k = 0; k < s->columns; k++) {
                    uint32_t i = (n + k) % s->columns;
                    if (strlen(s->names[i]) == len && memcmp(s->names[i], name, len) == 0) { at = i; goto known; }
                }
                // Later names are found while looking. While loading, the columns are chosen already.
                if (t->stage & 16) {
                    at = UINT32_MAX;
                    snprintf(s->why, sizeof s->why, "This has a value called %.*s, which the rows before did not have.", (int)(len < 80 ? len : 80), name);
                    s->odd = s->why;
                } else {
                    at = s->columns;
                    uint32_t many = s->columns + 1;
                    s->names = realloc(s->names, many * sizeof *s->names);
                    s->types = realloc(s->types, many * sizeof *s->types);
                    if (!s->names || !s->types) abort();
                    s->names[at] = malloc(len + 1);
                    if (!s->names[at]) abort();
                    memcpy(s->names[at], name, len);
                    s->names[at][len] = 0;
                    s->types[at] = NULL;
                    s->columns = many;
                    json_room(t, many + 1);
                }
            known:
                free(plain.data);
            } else if (at >= s->columns) {
                json_room(t, at + 2);
                if (!(t->stage & 16)) {
                    s->names = realloc(s->names, (at + 1) * sizeof *s->names);
                    s->types = realloc(s->types, (at + 1) * sizeof *s->types);
                    if (!s->names || !s->types) abort();
                    s->names[at] = NULL;
                    s->types[at] = NULL;
                    s->columns = at + 1;
                    source_name(s, at, "", 0);
                }
            }
            const char *stop = json_over(p, end, 0);
            const char *from = blank(p, end);
            if (at != UINT32_MAX) {
                json_cell(t, at, from, stop);
                // Between two databases this is a value of JSON, as `json_row` writes it.
                if (s->cells[at].null && stop < end && *stop == ' ' && is_cross(s->path)) s->cells[at].null = false;
            }
            n = at == UINT32_MAX ? n + 1 : at + 1;
            p = blank(stop, end);
            if (p < end && *p == ',') p = blank(p + 1, end);
        }
        s->count = list && n > s->columns ? n : s->columns;
    } else {
        // A list of plain values is one column.
        if (s->columns == 0) { source_columns(s, 1); source_name(s, 0, "value", 5); json_room(t, 2); }
        json_cell(t, 0, p, end);
        s->count = 1;
    }
    for (uint32_t i = 0; i < s->count; i++) if (!s->cells[i].data) s->cells[i].data = t->plain.data ? t->plain.data + t->starts[i] : "";
    return source_row(s);
}

static uint64_t lines_in(const char *p, const char *end) { uint64_t n = 0; for (; (p = memchr(p, '\n', (size_t)(end - p))); p++) n++; return n; }

// Stages of a JSON file. The first letter decides. 16 stands for columns that are chosen already.
enum { AT_START, IN_LIST, IN_LINES, IN_OUTER, AT_END };

static size_t json_take(Text *t, char *data, size_t n, bool last) {
    Source *s = t->s;
    const char *p = data, *end = data + n, *done = data;
    int chosen = t->stage & 16, stage = t->stage & 15;
    while (!s->stopped && !s->problem) {
        const char *from = blank(p, end);
        if (from == end) { s->at += lines_in(done, end); done = end; break; }
        if (stage == AT_END) { source_fail(s, "Something follows the end of the list."); break; }
        if (stage == AT_START) {
            if (*from == '[') {
                // Lines can be lists too. Then the first one ends before the file does.
                const char *stop = json_over(from, end, 0), *in = blank(from + 1, end);
                if (in == end && !last) break;
                const char *after = stop ? blank(stop, end) : NULL;
                if (stop && after < end && *after == '[') stage = IN_LINES;
                else { stage = IN_LIST; p = from + 1; }
                continue;
            }
            if (*from != '{') { source_fail(s, "This is not JSON."); break; }
            const char *stop = json_over(from, end, 0);
            if (stop && (blank(stop, end) < end || last)) {
                // A single object may only be the wrapping around a list of rows.
                const char *in = NULL;
                if (last && blank(stop, end) == end) for (const char *q = blank(from + 1, stop); q < stop && *q == '"';) {
                    q = blank(blank(json_over(q, stop, 0), stop) + 1, stop);
                    if (*q == '[' && blank(q + 1, stop) < stop && *blank(q + 1, stop) == '{') { in = q; break; }
                    q = blank(json_over(q, stop, 0), stop);
                    if (q < stop && *q == ',') q = blank(q + 1, stop);
                }
                if (in) { stage = IN_LIST; p = in + 1; s->own = s; continue; }
                stage = IN_LINES;
                continue;
            }
            // It goes on for long, so it is a wrapping. The list begins behind the first name that has one.
            if (!last && n < 1 << 20) break;
            stage = IN_OUTER;
            p = from + 1;
            continue;
        }
        if (stage == IN_OUTER) {
            const char *q = *from == ',' ? blank(from + 1, end) : from;
            if (q < end && *q == '}') { source_fail(s, "There is no list of rows in this file."); break; }
            const char *stop = json_over(q, end, 0);
            if (!stop) { if (last) source_fail(s, "This JSON ends too early, or has a mistake in it."); break; }
            const char *value = blank(stop, end);
            if (value < end) value = blank(value + 1, end);
            const char *in = value < end ? blank(value + 1, end) : end;
            if (in == end) { if (last) source_fail(s, "This JSON ends too early, or has a mistake in it."); break; }
            if (*value == '[' && *in == '{') { stage = IN_LIST; p = value + 1; s->own = s; continue; }
            stop = json_over(value, end, 0);
            if (!stop) { if (last) source_fail(s, "This JSON ends too early, or has a mistake in it."); break; }
            p = stop;
            continue;
        }
        if (stage == IN_LIST) {
            if (*from == ',') from = blank(from + 1, end);
            if (from == end) { if (last) source_fail(s, "The list in this file is never closed."); break; }
            if (*from == ']') {
                // After the rows, a wrapping goes on with things that are no rows.
                if (s->own) { s->stopped = true; t->stage = AT_END; break; }
                stage = AT_END;
                p = from + 1;
                continue;
            }
        } else if (*from == ',') from = blank(from + 1, end);
        const char *stop = from < end ? json_over(from, end, 0) : NULL;
        // A number at the very end of what came may go on.
        if (!stop || (stop == end && !last && *from != '{' && *from != '[' && *from != '"')) {
            if (!last && (!stop && n < LONGEST_ROW)) {
                // A mistake inside a line is not waited out. Every line stands for itself.
                const char *line = stage == IN_LINES ? memchr(from, '\n', (size_t)(end - from)) : NULL;
                if (!line) break;
                stop = line;
            } else if (!last) break;
            s->line = s->at + lines_in(done, from);
            if (stage == IN_LINES) {
                const char *line = memchr(from, '\n', (size_t)(end - from));
                s->at = s->line;
                done = p = line ? line : end;
                s->odd = "This line is not JSON.";
                s->count = 1;
                source_room(s, 1);
                s->cells[0] = (Cell){ from, (size_t)(p - from), false, false };
                if (!source_row(s)) break;
                continue;
            }
            source_fail(s, "This JSON ends too early, or has a mistake in it.");
            break;
        }
        s->line = s->at + lines_in(done, from);
        s->at = s->line + lines_in(from, stop);
        done = p = stop;
        if (!json_one(t, from, stop)) break;
    }
    if (last && !s->stopped && !s->problem && stage != AT_END && stage != IN_LINES && stage != AT_START) source_fail(s, "The list in this file is never closed.");
    if (s->problem && !s->line) s->line = 1;
    t->stage = stage | chosen;
    // What was not finished is read again, so its lines are not counted yet.
    if (p > done) { s->at += lines_in(done, p); done = p; }
    return (size_t)(done - data);
}

// Turns what came into UTF-8.
static void letters(Text *t, const uint8_t *p, size_t n) {
    Buf *o = &t->s->text;
    int code = t->s->code;
    if (code == CODE_UTF8) { buf_add(o, p, n); return; }
    // These differ from the first letters of Unicode in the place where control characters would be.
    static const uint16_t odd[32] = { 0x20AC, 0x81, 0x201A, 0x192, 0x201E, 0x2026, 0x2020, 0x2021, 0x2C6, 0x2030, 0x160, 0x2039, 0x152, 0x8D, 0x17D, 0x8F, 0x90, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x2DC, 0x2122, 0x161, 0x203A, 0x153, 0x9D, 0x17E, 0x178 };
    buf_room(o, n * 3 + 8);
    char *to = o->data + o->len;
#define PUT(v) do { uint32_t x = (v); if (x < 0x80) *to++ = (char)x; else if (x < 0x800) { *to++ = (char)(0xC0 | x >> 6); *to++ = (char)(0x80 | (x & 63)); } \
    else if (x < 0x10000) { *to++ = (char)(0xE0 | x >> 12); *to++ = (char)(0x80 | (x >> 6 & 63)); *to++ = (char)(0x80 | (x & 63)); } \
    else { *to++ = (char)(0xF0 | x >> 18); *to++ = (char)(0x80 | (x >> 12 & 63)); *to++ = (char)(0x80 | (x >> 6 & 63)); *to++ = (char)(0x80 | (x & 63)); } } while (0)
    if (code == CODE_WINDOWS) for (size_t i = 0; i < n; i++) PUT(p[i] >= 128 && p[i] < 160 ? odd[p[i] - 128] : p[i]);
    else for (size_t i = 0; i < n; i++) {
        t->half[t->halves++] = p[i];
        if (t->halves < 2) continue;
        int lo = code == CODE_WIDE_LITTLE ? 0 : 1;
        uint32_t v = t->half[lo] | (uint32_t)t->half[1 - lo] << 8;
        if (v >= 0xD800 && v < 0xDC00) {
            if (t->halves < 4) continue;
            uint32_t w = t->half[2 + lo] | (uint32_t)t->half[3 - lo] << 8;
            v = w >= 0xDC00 && w < 0xE000 ? 0x10000 + ((v - 0xD800) << 10) + (w - 0xDC00) : 0xFFFD;
        }
        t->halves = 0;
        PUT(v);
    }
#undef PUT
    o->len = (size_t)(to - o->data);
}

static bool feed(Text *t, const uint8_t *p, size_t n, bool last) {
    Source *s = t->s;
    letters(t, p, n);
    // A statement gets a zero byte behind it for a moment.
    buf_room(&s->text, 1);
    if (!t->begun && s->form != FORM_CSV && s->form != FORM_TSV) t->begun = true;
    size_t skip = t->from == 0 && s->text.len >= 3 && !memcmp(s->text.data, "\xEF\xBB\xBF", 3) ? 3 : 0;
    if (t->from == 0 && s->text.len < 3 && !last) return true;
    t->from = 1;
    char *data = s->text.data + skip;
    size_t n1 = s->text.len - skip;
    size_t used = skip + (s->form == FORM_CSV || s->form == FORM_TSV ? csv_take(t, data, n1, last) : s->form == FORM_SQL ? script_take(s->script, data, n1, last) : json_take(t, data, n1, last));
    if (used && !s->stopped) { memmove(s->text.data, s->text.data + used, s->text.len - used); s->text.len -= used; }
    if (s->text.len > LONGEST_ROW) return source_fail(s, s->form == FORM_SQL ? "One statement is longer than 256 MB. A quote may never be closed." : "One row is longer than 256 MB. A quote may never be closed.");
    return !s->stopped && !s->problem;
}

typedef struct {
    Source *s;
    Text *t;
    int fd;
    uint8_t block[1 << 18];
    size_t from, have;
    uint64_t read;
    bool failed;
    // Only the beginning is wanted, and goes here.
    Buf *start;
} Packed;

static size_t packed_more(void *arg, const uint8_t **data) {
    Packed *p = arg;
    if (p->from == p->have) {
        ssize_t n;
        // Another database may think for minutes before its first row, and stopping must not wait for that.
        if (p->s->ends) for (struct pollfd one = { p->fd, POLLIN, 0 }; poll(&one, 1, 100) == 0;) if (*p->s->ends) { p->s->stopped = true; return 0; }
        while ((n = read(p->fd, p->block, sizeof p->block)) < 0 && errno == EINTR) {}
        if (n < 0) { p->failed = true; return 0; }
        p->from = 0;
        p->have = (size_t)n;
        p->read += (uint64_t)n;
        if (p->s->seen) *p->s->seen = p->read;
    }
    *data = p->block + p->from;
    size_t n = p->have - p->from;
    p->from = p->have;
    return n;
}

static bool packed_take(void *arg, const uint8_t *data, size_t n) {
    Packed *p = arg;
    if (!p->start) return feed(p->t, data, n, false);
    buf_add(p->start, data, n);
    return p->start->len < sizeof p->block;
}

static bool text_read(Source *s) {
    int fd = is_cross(s->path) ? cross_read(s->path) : open(s->path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return source_fail(s, strerror(errno));
    Packed *p = calloc(1, sizeof *p);
    Text *t = calloc(1, sizeof *t);
    if (!p || !t) abort();
    *t = (Text){ .s = s };
    p->s = s; p->t = t; p->fd = fd;
    // While loading, the names were chosen before.
    if (s->form != FORM_CSV && s->form != FORM_TSV && s->columns) t->stage = 16;
    s->at = 1;
    s->text.len = 0;
    s->stopped = false;
    uint8_t head[2];
    bool packed = pread(fd, head, 2, 0) == 2 && head[0] == 0x1f && head[1] == 0x8b;
    if (packed) {
        if (!gunzip_all(packed_more, packed_take, p) && !s->stopped && !s->problem) source_fail(s, p->failed ? strerror(errno) : "This packed file is damaged, or its end is missing.");
    } else {
        for (const uint8_t *d; !s->stopped && !s->problem;) {
            size_t n = packed_more(p, &d);
            if (n == 0) break;
            feed(t, d, n, false);
        }
        if (p->failed) source_fail(s, strerror(errno));
    }
    // Rows from another database can end early too, and that has to be known before any of them is kept.
    char why[600];
    if (is_cross(s->path) && !s->stopped && !s->problem && !cross_whole(s->path, why, sizeof why)) source_fail(s, why);
    if (!s->stopped && !s->problem) feed(t, (const uint8_t *)"", 0, true);
    close(fd);
    free(t->plain.data);
    free(t->starts);
    free(t);
    free(p);
    s->own = NULL;
    return !s->problem;
}

bool source_read(Source *s) {
    struct stat about;
    if (is_cross(s->path)) return text_read(s);
    if (stat(s->path, &about) != 0) return source_fail(s, strerror(errno));
    if (S_ISDIR(about.st_mode)) return source_fail(s, "This is a folder.");
    s->size = (uint64_t)about.st_size;
    if (s->form == FORM_EXCEL) return book_read(s);
    if (s->form == FORM_PARQUET) return parquet_read(s);
    return text_read(s);
}

static bool is_utf8(const uint8_t *p, size_t n) {
    for (size_t i = 0; i < n;) {
        int more = p[i] < 0x80 ? 0 : p[i] >= 0xC2 && p[i] < 0xE0 ? 1 : p[i] >= 0xE0 && p[i] < 0xF0 ? 2 : p[i] >= 0xF0 && p[i] < 0xF5 ? 3 : -1;
        if (more < 0) return false;
        // A letter at the very end may only be cut.
        for (int k = 1; k <= more; k++) { if (i + (size_t)k >= n) return true; if ((p[i + (size_t)k] & 0xC0) != 0x80) return false; }
        i += (size_t)more + 1;
    }
    return true;
}

static bool looks_like_value(const Cell *c) {
    int kind;
    char out[48];
    if (c->null || c->len == 0) return true;
    if (plain_number(c->data, c->len)) return true;
    for (int order = 0; order < 3; order++) if (read_when(c->data, c->len, order, &kind, out)) return true;
    return (c->len == 4 && !strncasecmp(c->data, "true", 4)) || (c->len == 5 && !strncasecmp(c->data, "false", 5));
}

typedef struct { uint32_t rows, first, same, numbers, commas, texts; bool head_values, body_values; } Shape;

static bool shape_row(Source *s, void *arg) {
    Shape *a = arg;
    if (a->rows == 0) { a->first = s->count; for (uint32_t i = 0; i < s->count; i++) a->head_values |= !s->cells[i].null && s->cells[i].len && looks_like_value(&s->cells[i]); }
    else {
        a->same += s->count == a->first && !s->odd;
        for (uint32_t i = 0; i < s->count; i++) {
            const Cell *c = &s->cells[i];
            if (c->null) continue;
            if (looks_like_value(c)) a->body_values = true;
            if (plain_number(c->data, c->len) && memchr(c->data, '.', c->len)) a->numbers++;
            const char *comma = memchr(c->data, ',', c->len);
            if (comma && c->len < 40) {
                bool number = true;
                int commas = 0;
                for (size_t k = 0; k < c->len; k++) { commas += c->data[k] == ','; number &= isdigit((unsigned char)c->data[k]) || c->data[k] == ',' || c->data[k] == '.' || (k == 0 && c->data[k] == '-'); }
                a->commas += number && commas == 1;
            }
        }
    }
    return ++a->rows < 200;
}

void source_guess(Source *s, bool names_known) {
    int fd = open(s->path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) { source_fail(s, strerror(errno)); return; }
    Packed *p = calloc(1, sizeof *p);
    if (!p) abort();
    p->s = s; p->fd = fd;
    Buf start = { 0 };
    p->start = &start;
    const uint8_t *d;
    size_t n = packed_more(p, &d);
    if (n > 4 && !memcmp(d, "PAR1", 4)) s->form = FORM_PARQUET;
    else if (n > 4 && !memcmp(d, "PK\3\4", 4)) s->form = FORM_EXCEL;
    if (s->form == FORM_PARQUET || s->form == FORM_EXCEL) goto done;
    if (n > 2 && d[0] == 0x1f && d[1] == 0x8b) {
        p->from = 0;
        gunzip_all(packed_more, packed_take, p);
    } else buf_add(&start, d, n);
done:
    close(fd);
    free(p);
    if (s->form == FORM_PARQUET || s->form == FORM_EXCEL) { free(start.data); return; }
    const uint8_t *b = (const uint8_t *)start.data;
    n = start.len;
    s->code = n >= 2 && b[0] == 0xFF && b[1] == 0xFE ? CODE_WIDE_LITTLE : n >= 2 && b[0] == 0xFE && b[1] == 0xFF ? CODE_WIDE_BIG : is_utf8(b, n) ? CODE_UTF8 : CODE_WINDOWS;
    if (s->form == 255) {
        size_t i = n >= 3 && !memcmp(b, "\xEF\xBB\xBF", 3) ? 3 : 0;
        while (i < n && isspace(b[i])) i++;
        s->form = i < n && (b[i] == '{' || b[i] == '[') ? FORM_JSON : FORM_CSV;
    }
    if (s->form == FORM_CSV || s->form == FORM_TSV) {
        Text t = { .s = s };
        letters(&t, b, n);
        static const char tries[] = ",;\t|";
        double best = -1;
        for (int i = 0; i < 4; i++) {
            Source one = { .form = s->form, .apart = tries[i], .bare = true, .at = 1, .row = shape_row };
            Shape shape = { 0 };
            Text u = { .s = &one };
            one.arg = &shape;
            buf_add(&one.text, s->text.data, s->text.len);
            size_t skip = one.text.len >= 3 && !memcmp(one.text.data, "\xEF\xBB\xBF", 3) ? 3 : 0;
            // The end may be cut, so the last row only counts when nothing else is there.
            csv_take(&u, one.text.data + skip, one.text.len - skip, false);
            if (shape.rows == 0) { one.at = 1; one.stopped = false; csv_take(&u, one.text.data + skip, one.text.len - skip, true); }
            double fits = shape.first < 2 ? 0 : (double)shape.first * (shape.rows > 1 ? (double)shape.same / (shape.rows - 1) * (double)shape.same / (shape.rows - 1) : 0.5);
            if (s->apart == 0 ? fits > best : tries[i] == s->apart) {
                best = fits;
                if (!names_known) s->bare = shape.head_values && shape.body_values;
                s->comma = tries[i] != ',' && shape.commas > shape.numbers;
                if (s->apart == 0 && fits > 0) s->own = (void *)&tries[i];
            }
            source_columns(&one, 0);
            free(one.names); free(one.types); free(one.cells); free(one.text.data); free(one.problem);
        }
        if (s->apart == 0) s->apart = s->own ? *(const char *)s->own : s->form == FORM_TSV ? '\t' : ',';
        s->own = NULL;
        s->text.len = 0;
    }
    free(start.data);
}
