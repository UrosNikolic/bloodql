// Reads Excel files. A workbook is a zip with the texts, the looks of cells, and one file for every sheet.
#include "read.h"
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

enum { MOST_TEXT = 1 << 30 };

static uint32_t get16(const uint8_t *p) { return p[0] | (uint32_t)p[1] << 8; }
static uint32_t get32(const uint8_t *p) { return get16(p) | get16(p + 2) << 16; }
static uint64_t get64(const uint8_t *p) { return get32(p) | (uint64_t)get32(p + 4) << 32; }

typedef struct { char *name; uint64_t at, packed, size; int way; } Part;

typedef struct {
    Source *s;
    int fd;
    Part *parts;
    size_t count;
    // All shared texts one after another, and where each begins.
    Buf texts;
    size_t *starts, many, room;
    // For every look of a cell, whether it shows a date.
    uint8_t *dated;
    size_t looks, looks_room;
    bool since1904;
    // What stands between two tags, and what the tags so far mean.
    void (*open)(void *arg, const char *name, const char *tag, const char *end, bool alone);
    void (*shut)(void *arg, const char *name);
    void (*said)(void *arg, const char *p, size_t n);
    Buf text, said_text;
    int in;
    bool in_value;
    // The part that is being unpacked.
    uint8_t *block;
    uint64_t left;
    uint32_t row, column;
    char kind[12];
    size_t look;
    bool begun, any;
    uint64_t passed;
    Buf plain;
    size_t *spots;
    uint32_t spots_room;
} Book;

static size_t part_more(void *arg, const uint8_t **data) {
    Book *b = arg;
    if (b->left == 0) return 0;
    ssize_t n;
    while ((n = read(b->fd, b->block, b->left < 1 << 16 ? (size_t)b->left : 1 << 16)) < 0 && errno == EINTR) {}
    if (n <= 0) return 0;
    b->left -= (uint64_t)n;
    b->passed += (uint64_t)n;
    if (b->s->seen) *b->s->seen = b->passed;
    *data = b->block;
    return (size_t)n;
}

// The value of an attribute, as it stands in the tag.
static size_t attribute(const char *tag, const char *end, const char *name, const char **out) {
    size_t n = strlen(name);
    for (const char *p = tag; p + n + 2 < end; p++) {
        if ((p == tag || p[-1] == ' ' || p[-1] == '\n' || p[-1] == '\t' || p[-1] == '\r') && !memcmp(p, name, n) && p[n] == '=' && (p[n + 1] == '"' || p[n + 1] == '\'')) {
            const char *stop = memchr(p + n + 2, p[n + 1], (size_t)(end - p - n - 2));
            if (!stop) return 0;
            *out = p + n + 2;
            return (size_t)(stop - *out);
        }
    }
    return 0;
}

static void plain_letters(Buf *o, const char *p, size_t n) {
    const char *end = p + n;
    while (p < end) {
        const char *q = memchr(p, '&', (size_t)(end - p));
        if (!q) q = end;
        buf_add(o, p, (size_t)(q - p));
        if ((p = q) == end) break;
        const char *stop = memchr(p, ';', (size_t)(end - p));
        if (!stop || stop - p > 12) { buf_add(o, p++, 1); continue; }
        static const char *const names[] = { "&lt;", "&gt;", "&amp;", "&quot;", "&apos;" };
        bool known = false;
        for (int i = 0; i < 5; i++) if (!strncmp(p, names[i], strlen(names[i]))) { buf_add(o, &"<>&\"'"[i], 1); known = true; }
        if (!known && p[1] == '#') letter_add(o, (uint32_t)strtoul(p + (p[2] == 'x' ? 3 : 2), NULL, p[2] == 'x' ? 16 : 10));
        p = stop + 1;
    }
}

// Texts can have letters written as _x000D_, which is how control characters are kept.
static void unhidden(Buf *b, size_t from) {
    char *p = b->data + from, *end = b->data + b->len, *to = p;
    while (p < end) {
        if (*p == '_' && end - p >= 7 && p[1] == 'x' && p[6] == '_') {
            char hex[5] = { p[2], p[3], p[4], p[5], 0 }, *stop;
            unsigned long v = strtoul(hex, &stop, 16);
            if (!*stop && v < 128) { *to++ = (char)v; p += 7; continue; }
        }
        *to++ = *p++;
    }
    b->len = (size_t)(to - b->data);
}

// Takes the XML as it comes and tells about each tag. Names lose what stands in front of a colon.
static bool xml_take(void *arg, const uint8_t *data, size_t n) {
    Book *b = arg;
    buf_add(&b->text, data, n);
    // Reading a number or a name goes on until something ends it.
    buf_room(&b->text, 1);
    b->text.data[b->text.len] = 0;
    char *p = b->text.data, *end = p + b->text.len;
    while (p < end && !b->s->stopped && !b->s->problem) {
        if (*p != '<') {
            char *stop = memchr(p, '<', (size_t)(end - p));
            if (!stop) break;
            if (b->in_value) b->said(b, p, (size_t)(stop - p));
            p = stop;
            continue;
        }
        if (end - p >= 4 && !memcmp(p, "<!--", 4)) {
            char *stop = memmem(p, (size_t)(end - p), "-->", 3);
            if (!stop) break;
            p = stop + 3;
            continue;
        }
        char *stop = memchr(p, '>', (size_t)(end - p));
        // A > can stand inside of an attribute.
        for (char *q = p; stop && (q = memchr(q, '"', (size_t)(stop - q)));) {
            char *shut = memchr(q + 1, '"', (size_t)(end - q - 1));
            if (!shut) { stop = NULL; break; }
            if (shut > stop) stop = memchr(shut, '>', (size_t)(end - shut));
            q = shut + 1;
            if (stop && q > stop) break;
        }
        if (!stop) break;
        bool closes = p[1] == '/', alone = stop[-1] == '/';
        char name[40];
        size_t k = 0;
        for (char *q = p + 1 + closes; q < stop && *q != ' ' && *q != '/' && *q != '\n' && *q != '\r' && *q != '\t'; q++) { if (*q == ':') { k = 0; continue; } if (k < sizeof name - 1) name[k++] = *q; }
        name[k] = 0;
        if (closes) b->shut(b, name);
        else { b->open(b, name, p + 1, alone ? stop - 1 : stop, alone); if (alone) b->shut(b, name); }
        p = stop + 1;
    }
    size_t used = (size_t)(p - b->text.data);
    memmove(b->text.data, p, b->text.len - used);
    b->text.len -= used;
    if (b->text.len > 64 << 20) return source_fail(b->s, "This workbook is damaged.");
    return !b->s->stopped && !b->s->problem;
}

static bool part_read(Book *b, const char *name, void (*open_tag)(void *, const char *, const char *, const char *, bool), void (*shut_tag)(void *, const char *), void (*said)(void *, const char *, size_t)) {
    Part *part = NULL;
    for (size_t i = 0; i < b->count; i++) if (strcasecmp(b->parts[i].name, name) == 0) part = &b->parts[i];
    if (!part) return false;
    uint8_t head[30];
    if (pread(b->fd, head, 30, (off_t)part->at) != 30 || get32(head) != 0x04034b50) return source_fail(b->s, "This workbook is damaged.");
    if (lseek(b->fd, (off_t)(part->at + 30 + get16(head + 26) + get16(head + 28)), SEEK_SET) < 0) return source_fail(b->s, strerror(errno));
    b->left = part->packed;
    b->open = open_tag;
    b->shut = shut_tag;
    b->said = said;
    b->text.len = 0;
    b->in = 0;
    b->in_value = false;
    if (part->way == 8) { if (!inflate_all(part_more, xml_take, b) && !b->s->stopped && !b->s->problem) return source_fail(b->s, "This workbook is damaged."); }
    else if (part->way == 0) { const uint8_t *d; for (size_t n; (n = part_more(b, &d)) && xml_take(b, d, n);) {} }
    else return source_fail(b->s, "This workbook is packed in a way that cannot be read here.");
    return !b->s->problem;
}

static bool parts_find(Book *b) {
    uint8_t tail[65558 + 20];
    off_t size = lseek(b->fd, 0, SEEK_END);
    size_t n = size < (off_t)sizeof tail ? (size_t)size : sizeof tail;
    if (n < 22 || pread(b->fd, tail, n, size - (off_t)n) != (ssize_t)n) return false;
    size_t at = n - 22;
    while (get32(tail + at) != 0x06054b50) if (at-- == 0) return false;
    uint64_t count = get16(tail + at + 10), long_ = get32(tail + at + 12), from = get32(tail + at + 16);
    if ((count == 0xffff || from == 0xffffffff) && at >= 20 && get32(tail + at - 20) == 0x07064b50) {
        uint8_t big[56];
        if (pread(b->fd, big, 56, (off_t)get64(tail + at - 12)) != 56 || get32(big) != 0x06064b50) return false;
        count = get64(big + 32);
        long_ = get64(big + 40);
        from = get64(big + 48);
    }
    if (long_ > 1 << 28 || count > 1 << 20) return false;
    uint8_t *list = malloc(long_ + 1);
    b->parts = calloc(count + 1, sizeof *b->parts);
    if (!list || !b->parts) abort();
    bool ok = pread(b->fd, list, long_, (off_t)from) == (ssize_t)long_;
    for (uint64_t p = 0; ok && b->count < count;) {
        if (p + 46 > long_ || get32(list + p) != 0x02014b50) { ok = false; break; }
        size_t name = get16(list + p + 28), extra = get16(list + p + 30), note = get16(list + p + 32);
        if (p + 46 + name + extra + note > long_) { ok = false; break; }
        Part *one = &b->parts[b->count++];
        *one = (Part){ strndup((char *)list + p + 46, name), get32(list + p + 42), get32(list + p + 20), get32(list + p + 24), (int)get16(list + p + 10) };
        for (size_t e = p + 46 + name, stop = e + extra; e + 4 <= stop; e += 4 + get16(list + e + 2)) {
            if (get16(list + e) != 1) continue;
            size_t k = e + 4;
            if (one->size == 0xffffffff && k + 8 <= stop) { one->size = get64(list + k); k += 8; }
            if (one->packed == 0xffffffff && k + 8 <= stop) { one->packed = get64(list + k); k += 8; }
            if (one->at == 0xffffffff && k + 8 <= stop) one->at = get64(list + k);
        }
        p += 46 + name + extra + note;
    }
    free(list);
    return ok;
}

// ---- the parts

static void no_text(void *arg, const char *p, size_t n) { (void)arg; (void)p; (void)n; }
static void no_end(void *arg, const char *name) { (void)arg; (void)name; }
static void gather(void *arg, const char *p, size_t n) { plain_letters(&((Book *)arg)->texts, p, n); }

static void texts_open(void *arg, const char *name, const char *tag, const char *end, bool alone) {
    (void)tag; (void)end; (void)alone;
    Book *b = arg;
    if (!strcmp(name, "si")) {
        if (b->many == b->room) { b->room = b->room ? b->room * 2 : 1024; b->starts = realloc(b->starts, (b->room + 1) * sizeof *b->starts); if (!b->starts) abort(); }
        b->starts[b->many++] = b->texts.len;
    } else if (!strcmp(name, "rPh")) b->in = 1;
    else if (!strcmp(name, "t")) b->in_value = b->in == 0;
}

static void texts_shut(void *arg, const char *name) {
    Book *b = arg;
    if (!strcmp(name, "t")) b->in_value = false;
    else if (!strcmp(name, "rPh")) b->in = 0;
    else if (!strcmp(name, "si") && b->many) { unhidden(&b->texts, b->starts[b->many - 1]); if (b->texts.len > MOST_TEXT) source_fail(b->s, "This workbook has more than 1 GB of text."); }
}

// Whether a way to show numbers shows a date. Letters in quotes and brackets mean something else.
static bool shows_date(const char *p, size_t n) {
    for (size_t i = 0; i < n; i++) {
        if (p[i] == '"') { while (++i < n && p[i] != '"') {} continue; }
        if (p[i] == '&' && n - i > 5 && !memcmp(p + i, "&quot;", 6)) { const char *q = memmem(p + i + 6, n - i - 6, "&quot;", 6); if (!q) return false; i = (size_t)(q - p) + 5; continue; }
        if (p[i] == '[') { bool time = i + 1 < n && strchr("hmsHMS", p[i + 1]); if (time) return true; while (i < n && p[i] != ']') i++; continue; }
        if (p[i] == '\\' || p[i] == '_' || p[i] == '*') { i++; continue; }
        if (strchr("dDmMyYhHsS", p[i])) return true;
    }
    return false;
}

typedef struct { int id; bool date; } Shown;
static void looks_open(void *arg, const char *name, const char *tag, const char *end, bool alone) {
    (void)alone;
    Book *b = arg;
    const char *v;
    size_t n;
    if (!strcmp(name, "cellXfs")) b->in = 1;
    else if (!strcmp(name, "numFmt")) {
        int id = attribute(tag, end, "numFmtId", &v) ? atoi(v) : -1;
        n = attribute(tag, end, "formatCode", &v);
        Shown one = { id, n && shows_date(v, n) };
        buf_add(&b->said_text, &one, sizeof one);
    } else if (!strcmp(name, "xf") && b->in == 1) {
        int id = attribute(tag, end, "numFmtId", &v) ? atoi(v) : 0;
        bool date = (id >= 14 && id <= 22) || (id >= 27 && id <= 36) || (id >= 45 && id <= 47) || (id >= 50 && id <= 58);
        for (size_t i = 0; i + sizeof(Shown) <= b->said_text.len; i += sizeof(Shown)) { Shown one; memcpy(&one, b->said_text.data + i, sizeof one); if (one.id == id) date = one.date; }
        if (b->looks == b->looks_room) { b->looks_room = b->looks_room ? b->looks_room * 2 : 256; b->dated = realloc(b->dated, b->looks_room); if (!b->dated) abort(); }
        b->dated[b->looks++] = date;
    }
}
static void looks_shut(void *arg, const char *name) { if (!strcmp(name, "cellXfs")) ((Book *)arg)->in = 0; }

typedef struct { char *name, *id; } Page;
static void pages_open(void *arg, const char *name, const char *tag, const char *end, bool alone) {
    (void)alone;
    Book *b = arg;
    const char *v;
    size_t n;
    if (!strcmp(name, "workbookPr")) { n = attribute(tag, end, "date1904", &v); b->since1904 = n && (*v == '1' || *v == 't'); }
    if (strcmp(name, "sheet")) return;
    Buf title = { 0 };
    n = attribute(tag, end, "name", &v);
    if (n) plain_letters(&title, v, n);
    buf_add(&title, "", 1);
    n = attribute(tag, end, "r:id", &v);
    if (!n) for (const char *p = tag; p + 5 <= end; p++) if (!memcmp(p, ":id=\"", 5)) { v = p + 5; const char *shut = memchr(v, '"', (size_t)(end - v > 0 ? end - v : 0)); n = shut ? (size_t)(shut - v) : 0; break; }
    Page one = { title.data, strndup(n ? v : "", n) };
    buf_add(&b->said_text, &one, sizeof one);
}

typedef struct { const char *id; char *target; } Link;
static void links_open(void *arg, const char *name, const char *tag, const char *end, bool alone) {
    (void)alone;
    Link *l = (Link *)((Book *)arg)->plain.data;
    const char *v, *t;
    size_t n = attribute(tag, end, "Id", &v), m = attribute(tag, end, "Target", &t);
    if (!strcmp(name, "Relationship") && n == strlen(l->id) && !memcmp(v, l->id, n) && !l->target) l->target = strndup(t, m);
}

// ---- a sheet

static bool row_done(Book *b) {
    Source *s = b->s;
    if (!b->any) return true;
    for (uint32_t i = 0; i < s->count; i++) if (!s->cells[i].data) s->cells[i].data = b->plain.data ? b->plain.data + b->spots[i] : "";
    s->line = b->row;
    if (!b->begun) {
        b->begun = true;
        source_columns(s, s->count);
        for (uint32_t i = 0; i < s->count; i++) source_name(s, i, s->bare ? "" : s->cells[i].data, s->bare || s->cells[i].null ? 0 : s->cells[i].len);
        if (!s->bare) return true;
    }
    return source_row(s);
}

static void sheet_open(void *arg, const char *name, const char *tag, const char *end, bool alone) {
    (void)alone;
    Book *b = arg;
    const char *v;
    size_t n;
    if (!strcmp(name, "row")) {
        n = attribute(tag, end, "r", &v);
        b->row = n ? (uint32_t)strtoul(v, NULL, 10) : b->row + 1;
        b->column = 0;
        b->any = false;
        b->plain.len = 0;
        b->s->count = 0;
    } else if (!strcmp(name, "c")) {
        n = attribute(tag, end, "r", &v);
        if (n) { uint32_t c = 0; for (size_t i = 0; i < n && v[i] >= 'A'; i++) c = c * 26 + (uint32_t)(v[i] & 31); if (c && c <= 16384) b->column = c - 1; }
        n = attribute(tag, end, "t", &v);
        snprintf(b->kind, sizeof b->kind, "%.*s", n ? (int)(n < 11 ? n : 11) : 1, n ? v : "n");
        n = attribute(tag, end, "s", &v);
        b->look = n ? strtoul(v, NULL, 10) : 0;
        b->said_text.len = 0;
    } else if (!strcmp(name, "v") || !strcmp(name, "t")) b->in_value = b->in == 0;
    else if (!strcmp(name, "rPh") || !strcmp(name, "f")) b->in = 1;
}

static void sheet_said(void *arg, const char *p, size_t n) { plain_letters(&((Book *)arg)->said_text, p, n); }

static size_t clock_text(int64_t sec, int64_t part, char *out) {
    int n = snprintf(out, 20, "%02d:%02d:%02d", (int)(sec / 3600), (int)(sec / 60 % 60), (int)(sec % 60));
    if (part % 1000) n += snprintf(out + n, 20, ".%06d", (int)part);
    else if (part) n += snprintf(out + n, 20, ".%03d", (int)(part / 1000));
    return (size_t)n;
}

// Days since the last day of 1899, or since 1904 on old Macs. Excel believes that 1900 had a 29 February.
static size_t date_text(double v, bool since1904, char *out) {
    if (since1904) v += 1462;
    if (!(v >= 0 && v < 2958466)) return 0;
    int64_t day = (int64_t)floor(v), micros = llround((v - floor(v)) * 86400000000.0);
    // Times that Excel worked out are a few millionths beside the second they mean.
    int64_t beside = micros % 1000000;
    if (beside <= 3) micros -= beside; else if (beside >= 999997) micros += 1000000 - beside;
    if (micros >= 86400000000) { micros -= 86400000000; day++; }
    int64_t sec = micros / 1000000, part = micros % 1000000;
    if (day == 0) return clock_text(sec, part, out);
    if (day < 60) day++;
    int64_t z = day - 25569 + 719468, era = z / 146097, doe = z - era * 146097, yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    int d = (int)(doy - (153 * mp + 2) / 5 + 1), m = (int)(mp < 10 ? mp + 3 : mp - 9), y = (int)(yoe + era * 400 + (m <= 2));
    int n = snprintf(out, 40, "%04d-%02d-%02d", y, m, d);
    if (micros) { out[n++] = ' '; n += (int)clock_text(sec, part, out + n); }
    return (size_t)n;
}

static void sheet_shut(void *arg, const char *name) {
    Book *b = arg;
    Source *s = b->s;
    if (!strcmp(name, "v") || !strcmp(name, "t")) b->in_value = false;
    else if (!strcmp(name, "rPh") || !strcmp(name, "f")) b->in = 0;
    else if (!strcmp(name, "row")) {
        row_done(b);
        // Its texts live in memory that the next cell can move, also when no new row begins for that cell.
        b->any = false;
        s->count = 0;
        b->plain.len = 0;
    }
    else if (!strcmp(name, "c")) {
        uint32_t at = b->column++;
        const char *v = b->said_text.data;
        size_t n = b->said_text.len;
        source_room(s, at + 1);
        if (b->spots_room < s->room) { b->spots_room = s->room; b->spots = realloc(b->spots, b->spots_room * sizeof *b->spots); if (!b->spots) abort(); }
        while (s->count <= at) s->cells[s->count++] = (Cell){ "", 0, true, false };
        Cell *c = &s->cells[at];
        if (n == 0 && strcmp(b->kind, "inlineStr")) return;
        b->any = true;
        c->null = false;
        buf_add(&b->said_text, "", 1);
        v = b->said_text.data;
        if (!strcmp(b->kind, "s")) {
            size_t i = strtoul(v, NULL, 10);
            if (i >= b->many) { c->null = true; return; }
            c->data = b->texts.data + b->starts[i];
            c->len = (i + 1 < b->many ? b->starts[i + 1] : b->texts.len) - b->starts[i];
            return;
        }
        if (!strcmp(b->kind, "e")) { c->null = true; s->odd = "A cell has an error instead of a value."; return; }
        c->data = NULL;
        b->spots[at] = b->plain.len;
        char out[48];
        if (!strcmp(b->kind, "b")) buf_say(&b->plain, *v == '1' ? "true" : "false");
        else if (!strcmp(b->kind, "n")) {
            size_t k = b->look < b->looks && b->dated[b->look] ? date_text(strtod(v, NULL), b->since1904, out) : 0;
            if (k) buf_add(&b->plain, out, k);
            else {
                // Excel writes 0.1 + 0.2 with all its digits. Fifteen of them are what it shows and what was meant.
                double d = strtod(v, NULL);
                if (n > 15 && fabs(d) < 1e15 && strchr(v, '.')) { k = (size_t)snprintf(out, sizeof out, "%.15g", d); buf_add(&b->plain, out, k); }
                else if (strchr(v, 'E') && fabs(d) < 1e15 && d == floor(d)) { k = (size_t)snprintf(out, sizeof out, "%.0f", d); buf_add(&b->plain, out, k); }
                else buf_add(&b->plain, v, n);
            }
        } else { buf_add(&b->plain, v, n); unhidden(&b->plain, b->spots[at]); }
        c->len = b->plain.len - b->spots[at];
    }
}

bool book_read(Source *s) {
    Book *b = calloc(1, sizeof *b);
    if (!b || !(b->block = malloc(1 << 16))) abort();
    b->s = s;
    s->stopped = false;
    b->fd = open(s->path, O_RDONLY | O_CLOEXEC);
    if (b->fd < 0) source_fail(s, strerror(errno));
    else if (!parts_find(b)) source_fail(s, "This is not an Excel file, or it is damaged.");
    else if (!part_read(b, "xl/workbook.xml", pages_open, no_end, no_text)) source_fail(s, "This is not an Excel file. Older .xls files have to be saved as .xlsx first.");
    size_t pages = b->said_text.len / sizeof(Page);
    Page *list = (Page *)b->said_text.data;
    b->said_text = (Buf){ 0 };
    Buf names = { 0 };
    Page *chosen = NULL;
    for (size_t i = 0; i < pages; i++) {
        if (i) buf_say(&names, "\n");
        buf_say(&names, list[i].name);
        if (!chosen && (!s->sheet || !*s->sheet || !strcmp(s->sheet, list[i].name))) chosen = &list[i];
    }
    buf_add(&names, "", 1);
    free(s->sheets);
    s->sheets = names.data;
    if (!s->problem && !chosen) source_fail(s, "There is no such sheet in this workbook.");
    if (!s->problem) {
        Link link = { chosen->id, NULL };
        buf_add(&b->plain, &link, sizeof link);
        part_read(b, "xl/_rels/workbook.xml.rels", links_open, no_end, no_text);
        char *target = ((Link *)b->plain.data)->target, where[300];
        snprintf(where, sizeof where, target && *target == '/' ? "%s" : "xl/%s", target ? target + (*target == '/') : "worksheets/sheet1.xml");
        free(target);
        b->plain.len = 0;
        if (!s->problem) part_read(b, "xl/sharedStrings.xml", texts_open, texts_shut, gather);
        if (!s->problem) part_read(b, "xl/styles.xml", looks_open, looks_shut, no_text);
        b->said_text.len = 0;
        b->passed = 0;
        for (size_t i = 0; i < b->count; i++) if (!strcasecmp(b->parts[i].name, where)) s->size = b->parts[i].packed;
        if (!s->problem && !part_read(b, where, sheet_open, sheet_shut, sheet_said)) source_fail(s, "The sheet is missing in this workbook.");
    }
    for (size_t i = 0; i < pages; i++) { free(list[i].name); free(list[i].id); }
    free(list);
    for (size_t i = 0; i < b->count; i++) free(b->parts[i].name);
    free(b->parts);
    free(b->texts.data);
    free(b->starts);
    free(b->dated);
    free(b->text.data);
    free(b->said_text.data);
    free(b->plain.data);
    free(b->spots);
    free(b->block);
    if (b->fd >= 0) close(b->fd);
    free(b);
    return !s->problem;
}
