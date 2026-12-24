// A first look at a file, on a thread of its own. It finds out how the file is written and what its columns hold, and
// brings the first rows.
#include "script.h"
#include <sys/stat.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

enum { MOST_ROWS = 100000, SHOWN = 200, MOST_BYTES = 32 << 20 };

typedef struct {
    Result *r;
    Source *src;
    Guess *guesses;
    uint32_t known, odd;
    uint64_t rows;
    // The first rows wait until all columns are known, since JSON can bring new ones later.
    Buf kept;
    uint32_t counts[SHOWN];
    uint64_t lines[SHOWN];
    bool more;
    Script script;
} Look;

static void grown(Look *k) {
    Source *s = k->src;
    if (s->columns <= k->known) return;
    k->guesses = realloc(k->guesses, s->columns * sizeof *k->guesses);
    if (!k->guesses) abort();
    memset(k->guesses + k->known, 0, (s->columns - k->known) * sizeof *k->guesses);
    // Whoever comes late had nothing in the rows before.
    for (uint32_t i = k->known; i < s->columns; i++) { k->guesses[i].nulls = k->rows; k->guesses[i].twins = k->rows > 0; }
    k->known = s->columns;
}

static bool look_row(Source *s, void *arg) {
    Look *k = arg;
    grown(k);
    bool json = s->form == FORM_JSON || s->form == FORM_LINES;
    if (k->rows < SHOWN) {
        k->counts[k->rows] = s->count;
        k->lines[k->rows] = s->line;
        for (uint32_t i = 0; i < s->count; i++) {
            const Cell *c = &s->cells[i];
            // A long text is only shown with its beginning.
            uint64_t n = c->null ? UINT64_MAX : c->len > 2000 ? 2000 : c->len;
            if (n == 2000) while (n && ((uint8_t)c->data[n] & 0xC0) == 0x80) n--;
            buf_add(&k->kept, &n, 8);
            if (!c->null) buf_add(&k->kept, c->data, n);
        }
    }
    bool broken = s->odd || ((s->form == FORM_CSV || s->form == FORM_TSV) && s->count != s->columns);
    k->odd += broken;
    if (!broken && k->rows < MOST_ROWS) for (uint32_t i = 0; i < s->columns; i++) guess_add(&k->guesses[i], s, i);
    k->rows++;
    // Every name in JSON matters, and only reading finds them.
    if (k->rows < MOST_ROWS && (!s->seen || *s->seen < MOST_BYTES)) return true;
    if (json && *s->seen < (uint64_t)1 << 30) return true;
    k->more = true;
    return false;
}

static bool look_statement(Script *c, char *sql, size_t n, uint64_t line) {
    Look *k = c->arg;
    if (k->rows < SHOWN) {
        char at[24];
        result_value(k->r, at, (size_t)snprintf(at, sizeof at, "%llu", (unsigned long long)line), false);
        size_t m = n > 2000 ? 2000 : n;
        while (m < n && m && ((uint8_t)sql[m] & 0xC0) == 0x80) m--;
        result_value(k->r, sql, m, false);
    }
    k->rows++;
    if (c->engine == 'p' && is_word(sql, "copy") && strcasestr(sql, "from stdin")) c->copying = true;
    if (*c->src->seen < MOST_BYTES) return true;
    k->more = true;
    return false;
}

static bool look_data(Script *c, const char *data, size_t n, bool done) {
    (void)data; (void)n; (void)done;
    if (*c->src->seen < MOST_BYTES) return true;
    ((Look *)c->arg)->more = true;
    return false;
}

Result *look_at(const Statement *st) {
    Result *r = result_new();
    Look *k = calloc(1, sizeof *k);
    if (!k) abort();
    _Atomic uint64_t seen = 0;
    Source *s = source_from(st);
    k->r = r;
    k->src = s;
    s->seen = &seen;
    s->row = look_row;
    s->arg = k;
    bool asked = s->form == 255, names = st->values[2] && *st->values[2] != '2', comma = st->values[3] && *st->values[3] != '2';
    bool with = s->comma;
    if (asked) {
        // The name says what it is, and where it does not, the first letter does.
        size_t n = strlen(s->path);
        if (n > 3 && !strcasecmp(s->path + n - 3, ".gz")) n -= 3;
        static const struct { const char *end; uint32_t form; } ends[] = { { ".csv", FORM_CSV }, { ".tsv", FORM_TSV }, { ".tab", FORM_TSV }, { ".json", FORM_JSON }, { ".jsonl", FORM_LINES }, { ".ndjson", FORM_LINES }, { ".sql", FORM_SQL }, { ".xlsx", FORM_EXCEL }, { ".xlsm", FORM_EXCEL }, { ".parquet", FORM_PARQUET } };
        s->form = 255;
        for (size_t i = 0; i < sizeof ends / sizeof *ends; i++) { size_t m = strlen(ends[i].end); if (n > m && !strncasecmp(s->path + n - m, ends[i].end, m)) s->form = ends[i].form; }
    }
    // Reading a sheet counts only that part of the workbook, so the file is asked.
    struct stat file;
    uint64_t size = stat(s->path, &file) == 0 ? (uint64_t)file.st_size : 0;
    source_guess(s, names);
    if (comma) s->comma = with;
    if (s->form == FORM_SQL) {
        k->script = (Script){ .engine = (char)(st->params > 7 && st->values[7] ? *st->values[7] : 'p'), .statement = look_statement, .data = look_data, .arg = k, .src = s };
        s->script = &k->script;
        result_columns(r, 2);
        r->names[0] = copy_text("Line"); r->types[0] = copy_text("bigint");
        r->names[1] = copy_text("Statement"); r->types[1] = copy_text("text");
    }
    if (!s->problem) source_read(s);
    r->affected = k->rows;
    r->written = size;
    r->position = k->odd;
    r->hint = copy_text(s->sheets);
    char how[100];
    snprintf(how, sizeof how, "%u %u %u %u %u %llu", s->form, (unsigned char)s->apart, s->bare, s->comma, (unsigned)s->code, (unsigned long long)s->total);
    r->command = copy_text(how);
    if (s->form != FORM_SQL && s->columns) {
        grown(k);
        result_columns(r, s->columns);
        for (uint32_t i = 0; i < s->columns; i++) {
            char word[64], more[120];
            uint64_t odd = 0;
            Guess *g = &k->guesses[i];
            guess_word(g, word, sizeof word, &odd);
            r->names[i] = copy_text(s->names[i]);
            r->types[i] = copy_text(s->types[i] ? s->types[i] : word);
            snprintf(more, sizeof more, "%llu %d %llu %llu", s->types[i] ? 0ull : (unsigned long long)odd, !g->twins && g->values > 0, (unsigned long long)g->longest, (unsigned long long)g->nulls);
            r->places[i] = copy_text(more);
        }
        const char *p = k->kept.data;
        for (uint64_t y = 0; y < k->rows && y < SHOWN; y++) {
            for (uint32_t i = 0; i < k->counts[y]; i++) {
                uint64_t n;
                memcpy(&n, p, 8);
                p += 8;
                if (i < s->columns) result_value(r, n == UINT64_MAX ? "" : p, n == UINT64_MAX ? 0 : n, n == UINT64_MAX);
                if (n != UINT64_MAX) p += n;
            }
            for (uint32_t i = k->counts[y]; i < s->columns; i++) result_value(r, "", 0, true);
        }
    }
    // Only now, since preparing the columns clears it.
    r->truncated = k->more;
    if (s->problem) {
        char why[600], at[40];
        snprintf(at, sizeof at, "Line %llu. ", (unsigned long long)s->line);
        snprintf(why, sizeof why, "%s%s", s->line > 1 ? at : "", s->problem);
        result_fail(r, BQL_ERROR, why);
    }
    for (uint32_t i = 0; i < k->known; i++) guess_free(&k->guesses[i]);
    free(k->guesses);
    free(k->kept.data);
    free(k);
    source_free(s);
    return r;
}
