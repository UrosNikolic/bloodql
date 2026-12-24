// Excel files. An xlsx is a zip of a few small XML files and one for each sheet, which is written while rows come.
#include "flow.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MOST_ROWS = 1048576, MOST_LETTERS = 32767, BLOCK = 1 << 18 };

typedef struct { char name[40]; uint32_t crc; uint64_t size, packed, at; } Entry;

typedef struct {
    Entry *entries;
    uint32_t count, sheets;
    Entry now;
    Buf xml;
    Deflate deflate;
    uint64_t row, cut;
    bool rounded, moved, open;
} Sheet;

static void put16(Buf *b, uint32_t v) { uint8_t x[2] = { (uint8_t)v, (uint8_t)(v >> 8) }; buf_add(b, x, 2); }
static void put32(Buf *b, uint32_t v) { put16(b, v & 0xffff); put16(b, v >> 16); }
static void put64(Buf *b, uint64_t v) { put32(b, (uint32_t)v); put32(b, (uint32_t)(v >> 32)); }

static void entry_begin(Flow *f, Sheet *s, const char *name) {
    s->now = (Entry){ .at = f->written + f->out.len };
    snprintf(s->now.name, sizeof s->now.name, "%s", name);
    s->xml.len = 0;
    s->deflate.bits = 0;
    s->deflate.count = 0;
    // The sizes follow the data, which bit 3 says. Bit 11 is for names in UTF-8. The date is 1 January 1980.
    put32(&f->out, 0x04034b50);
    put16(&f->out, 45);
    put16(&f->out, 8 | 2048);
    put16(&f->out, 8);
    put32(&f->out, 0x00210000);
    put32(&f->out, 0);
    put32(&f->out, 0xffffffff);
    put32(&f->out, 0xffffffff);
    put16(&f->out, (uint32_t)strlen(name));
    // With this part every reader expects sizes of 64 bits behind the data.
    put16(&f->out, 20);
    buf_say(&f->out, s->now.name);
    put16(&f->out, 1);
    put16(&f->out, 16);
    put64(&f->out, 0);
    put64(&f->out, 0);
}

static void entry_some(Flow *f, Sheet *s, bool last) {
    s->now.crc = crc32_more(s->now.crc, s->xml.data, s->xml.len);
    s->now.size += s->xml.len;
    size_t before = f->out.len;
    deflate_block(&s->deflate, &f->out, (const uint8_t *)s->xml.data, s->xml.len, last);
    s->now.packed += f->out.len - before;
    s->xml.len = 0;
}

static void entry_end(Flow *f, Sheet *s) {
    buf_add(&s->xml, "", 0);
    entry_some(f, s, true);
    put32(&f->out, 0x08074b50);
    put32(&f->out, s->now.crc);
    put64(&f->out, s->now.packed);
    put64(&f->out, s->now.size);
    s->entries = realloc(s->entries, (s->count + 1) * sizeof *s->entries);
    if (!s->entries) abort();
    s->entries[s->count++] = s->now;
}

// Text in XML. What XML cannot hold is written the way Excel does it.
static void xml_text(Buf *o, const char *p, size_t n) {
    size_t from = 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)p[i];
        const char *as = c == '&' ? "&amp;" : c == '<' ? "&lt;" : c == '>' ? "&gt;" : NULL;
        char odd[12];
        if (!as && (c < 32 && c != '\n' && c != '\t')) { snprintf(odd, sizeof odd, "_x%04X_", c); as = odd; }
        // A text that looks like one of those is written so that it stays itself.
        if (!as && c == '_' && n - i >= 7 && p[i + 1] == 'x' && p[i + 6] == '_') as = "_x005F_";
        if (!as) continue;
        buf_add(o, p + from, i - from);
        buf_say(o, as);
        from = i + 1;
    }
    buf_add(o, p + from, n - from);
}

static void words(Buf *o, const char *p, size_t n, const char *style, Sheet *s) {
    size_t letters = 0, at = 0;
    // Excel counts what is outside of the usual letters twice.
    while (at < n && letters < MOST_LETTERS) {
        unsigned char c = (unsigned char)p[at];
        size_t step = c < 0x80 ? 1 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
        letters += step == 4 ? 2 : 1;
        if (letters > MOST_LETTERS || at + step > n) break;
        at += step;
    }
    if (at < n) s->cut++;
    buf_say(o, "<c t=\"inlineStr\"");
    buf_say(o, style);
    buf_say(o, "><is><t xml:space=\"preserve\">");
    xml_text(o, p, at);
    buf_say(o, "</t></is></c>");
}

static void sheet_begin(Flow *f, Sheet *s, const Result *r) {
    (void)r;
    char name[40];
    snprintf(name, sizeof name, "xl/worksheets/sheet%u.xml", ++s->sheets);
    entry_begin(f, s, name);
    s->open = true;
    Buf *o = &s->xml;
    buf_say(o, "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\"><sheetViews><sheetView workbookViewId=\"0\"><pane ySplit=\"1\" topLeftCell=\"A2\" activePane=\"bottomLeft\" state=\"frozen\"/></sheetView></sheetViews><cols>");
    for (uint32_t i = 0; i < f->columns; i++) {
        size_t n = strlen(f->names[i]) + 3;
        int kind = f->kinds[i];
        size_t least = kind == KIND_STAMP || kind == KIND_MOMENT ? 20 : kind == KIND_DATE ? 12 : kind == KIND_TEXT ? 18 : 10;
        char col[100];
        snprintf(col, sizeof col, "<col min=\"%u\" max=\"%u\" width=\"%zu\" customWidth=\"1\"/>", i + 1, i + 1, n < least ? least : n > 60 ? 60 : n);
        buf_say(o, col);
    }
    if (!f->columns) buf_say(o, "<col min=\"1\" max=\"1\" width=\"10\"/>");
    buf_say(o, "</cols><sheetData><row>");
    for (uint32_t i = 0; i < f->columns; i++) words(o, f->names[i], strlen(f->names[i]), " s=\"1\"", s);
    buf_say(o, "</row>");
    s->row = 1;
}

static bool excel_begin(Flow *f, const Result *r) {
    (void)r;
    Sheet *s = calloc(1, sizeof *s);
    if (!s) abort();
    f->own = s;
    if (f->columns > 16384) return flow_fail(f, "Excel has room for 16,384 columns.");
    sheet_begin(f, s, r);
    return true;
}

static void sheet_end(Flow *f, Sheet *s) {
    buf_say(&s->xml, "</sheetData></worksheet>");
    entry_end(f, s);
    s->open = false;
}

// A day as Excel counts them, or false when it cannot.
static bool excel_day(const Cell *c, int kind, Sheet *s, char out[40]) {
    size_t n = c->len;
    if (kind == KIND_MOMENT) for (size_t i = 19; i < n; i++) if (c->data[i] == '+' || c->data[i] == '-' || c->data[i] == 'Z') { n = i; s->moved = true; break; }
    int64_t micros;
    bool zone;
    if (!read_stamp(c->data, n, &micros, &zone)) return false;
    int64_t days = micros / 86400000000, rest = micros % 86400000000;
    if (rest < 0) { rest += 86400000000; days--; }
    if (rest % 1000) {
        s->rounded = true;
        rest = (rest + 500) / 1000 * 1000;
        if (rest == 86400000000) { rest = 0; days++; }
    }
    // Before March 1900 Excel counts a day that never was, and after 9999 it stops.
    if (days + 25569 < 61 || days + 25569 > 2958465) return false;
    // Eleven digits of a day are finer than a microsecond.
    if (rest) snprintf(out, 40, "%lld.%011lld", (long long)days + 25569, (long long)((rest * 100000 + 43200) / 86400));
    else snprintf(out, 40, "%lld", (long long)days + 25569);
    return true;
}

static size_t weight(const char *p, size_t n) {
    size_t out = 0;
    bool begun = false;
    for (size_t i = 0; i < n && p[i] != 'e' && p[i] != 'E'; i++) if (p[i] >= '0' && p[i] <= '9') { if (p[i] != '0') begun = true; out += begun; }
    return out;
}

static bool excel_row(Flow *f, const Result *r) {
    Sheet *s = f->own;
    if (s->row == MOST_ROWS) { sheet_end(f, s); sheet_begin(f, s, r); }
    Buf *o = &s->xml;
    buf_say(o, "<row>");
    for (uint32_t i = 0; i < f->columns; i++) {
        const Cell *c = &f->cells[i];
        int kind = f->kinds[i];
        char day[40];
        if (c->null) { buf_say(o, "<c/>"); continue; }
        // Excel keeps 15 digits, so a longer number stays a text.
        if ((kind == KIND_WHOLE || kind == KIND_REAL || kind == KIND_EXACT) && plain_number(c->data, c->len) && (kind == KIND_REAL || weight(c->data, c->len) <= 15)) {
            buf_say(o, "<c><v>");
            buf_add(o, c->data, c->len);
            buf_say(o, "</v></c>");
        } else if (kind == KIND_BOOL && is_truth(c)) buf_say(o, c->data[0] == 't' || c->data[0] == '1' ? "<c t=\"b\"><v>1</v></c>" : "<c t=\"b\"><v>0</v></c>");
        else if ((kind == KIND_DATE || kind == KIND_STAMP || kind == KIND_MOMENT) && excel_day(c, kind, s, day)) {
            buf_say(o, kind == KIND_DATE ? "<c s=\"2\"><v>" : "<c s=\"3\"><v>");
            buf_say(o, day);
            buf_say(o, "</v></c>");
        } else words(o, c->data, c->len, "", s);
    }
    buf_say(o, "</row>");
    s->row++;
    if (o->len >= BLOCK) entry_some(f, s, false);
    return true;
}

static bool excel_end(Flow *f, const Result *r) {
    (void)r;
    Sheet *s = f->own;
    sheet_end(f, s);
    Buf *o = &s->xml;
    static const char head[] = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n";
    char part[400];
    entry_begin(f, s, "xl/workbook.xml");
    buf_say(o, head);
    buf_say(o, "<workbook xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\"><sheets>");
    // A sheet has at most 31 letters, and none of the ones that formulas use.
    char name[32] = "Rows";
    size_t n = 0;
    for (const char *p = f->name; *p && n < 24; p++) if (!strchr("[]*/\\?:'\"`<>&", *p) && (unsigned char)*p >= 32 && (unsigned char)*p < 127) name[n++] = *p;
    if (n) name[n] = 0;
    for (uint32_t i = 1; i <= s->sheets; i++) {
        if (i == 1) snprintf(part, sizeof part, "<sheet name=\"%s\" sheetId=\"1\" r:id=\"rId1\"/>", name);
        else snprintf(part, sizeof part, "<sheet name=\"%s %u\" sheetId=\"%u\" r:id=\"rId%u\"/>", name, i, i, i);
        buf_say(o, part);
    }
    buf_say(o, "</sheets></workbook>");
    entry_end(f, s);
    entry_begin(f, s, "xl/_rels/workbook.xml.rels");
    buf_say(o, head);
    buf_say(o, "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">");
    for (uint32_t i = 1; i <= s->sheets; i++) {
        snprintf(part, sizeof part, "<Relationship Id=\"rId%u\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" Target=\"worksheets/sheet%u.xml\"/>", i, i);
        buf_say(o, part);
    }
    snprintf(part, sizeof part, "<Relationship Id=\"rId%u\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" Target=\"styles.xml\"/></Relationships>", s->sheets + 1);
    buf_say(o, part);
    entry_end(f, s);
    entry_begin(f, s, "xl/styles.xml");
    buf_say(o, head);
    buf_say(o, "<styleSheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\"><numFmts count=\"2\"><numFmt numFmtId=\"164\" formatCode=\"yyyy\\-mm\\-dd\"/><numFmt numFmtId=\"165\" formatCode=\"yyyy\\-mm\\-dd\\ hh:mm:ss\"/></numFmts>"
        "<fonts count=\"2\"><font><sz val=\"11\"/><name val=\"Calibri\"/></font><font><b/><sz val=\"11\"/><name val=\"Calibri\"/></font></fonts><fills count=\"2\"><fill><patternFill patternType=\"none\"/></fill><fill><patternFill patternType=\"gray125\"/></fill></fills>"
        "<borders count=\"1\"><border><left/><right/><top/><bottom/><diagonal/></border></borders><cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/></cellStyleXfs>"
        "<cellXfs count=\"4\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\"/><xf numFmtId=\"0\" fontId=\"1\" fillId=\"0\" borderId=\"0\" xfId=\"0\" applyFont=\"1\"/><xf numFmtId=\"164\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\" applyNumberFormat=\"1\"/><xf numFmtId=\"165\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\" applyNumberFormat=\"1\"/></cellXfs></styleSheet>");
    entry_end(f, s);
    entry_begin(f, s, "_rels/.rels");
    buf_say(o, head);
    buf_say(o, "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\"><Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"xl/workbook.xml\"/></Relationships>");
    entry_end(f, s);
    entry_begin(f, s, "[Content_Types].xml");
    buf_say(o, head);
    buf_say(o, "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\"><Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/><Default Extension=\"xml\" ContentType=\"application/xml\"/><Override PartName=\"/xl/workbook.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml\"/><Override PartName=\"/xl/styles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml\"/>");
    for (uint32_t i = 1; i <= s->sheets; i++) {
        snprintf(part, sizeof part, "<Override PartName=\"/xl/worksheets/sheet%u.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>", i);
        buf_say(o, part);
    }
    buf_say(o, "</Types>");
    entry_end(f, s);
    // The list of what is inside, at the very end.
    uint64_t from = f->written + f->out.len;
    Buf *z = &f->out;
    for (uint32_t i = 0; i < s->count; i++) {
        const Entry *e = &s->entries[i];
        put32(z, 0x02014b50);
        put16(z, 45); put16(z, 45); put16(z, 8 | 2048); put16(z, 8);
        put32(z, 0x00210000);
        put32(z, e->crc);
        put32(z, 0xffffffff); put32(z, 0xffffffff);
        put16(z, (uint32_t)strlen(e->name)); put16(z, 28); put16(z, 0); put16(z, 0); put16(z, 0);
        put32(z, 0); put32(z, 0xffffffff);
        buf_say(z, e->name);
        put16(z, 1); put16(z, 24);
        put64(z, e->size); put64(z, e->packed); put64(z, e->at);
    }
    uint64_t end = f->written + f->out.len;
    put32(z, 0x06064b50); put64(z, 44); put16(z, 45); put16(z, 45); put32(z, 0); put32(z, 0);
    put64(z, s->count); put64(z, s->count); put64(z, end - from); put64(z, from);
    put32(z, 0x07064b50); put32(z, 0); put64(z, end); put32(z, 1);
    put32(z, 0x06054b50); put16(z, 0); put16(z, 0); put16(z, 0xffff); put16(z, 0xffff); put32(z, 0xffffffff); put32(z, 0xffffffff); put16(z, 0);
    if (s->cut || s->moved || s->rounded) {
        char note[300] = "";
        size_t k = 0;
        if (s->cut) k += (size_t)snprintf(note, sizeof note, "%llu %s longer than the 32,767 letters Excel allows and cut there.", (unsigned long long)s->cut, s->cut == 1 ? "text was" : "texts were");
        if (s->moved) k += (size_t)snprintf(note + k, sizeof note - k, "%sExcel has no time zones, so times are the ones the database shows.", k ? " " : "");
        if (s->rounded) snprintf(note + k, sizeof note - k, "%sTimes are rounded to a thousandth of a second.", k ? " " : "");
        free(f->note);
        f->note = copy_text(note);
    }
    return true;
}

static void excel_drop(Flow *f) {
    Sheet *s = f->own;
    if (!s) return;
    free(s->entries);
    free(s->xml.data);
    deflate_free(&s->deflate);
    free(s);
    f->own = NULL;
}

const Form sheet_form = { excel_begin, excel_row, excel_end, excel_drop };
