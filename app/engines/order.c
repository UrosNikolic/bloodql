// Sorts the rows of an answer, and compares two answers. Both work on what is already here, so nothing is
// asked of the database again.
#include "engine.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

typedef struct { const char *p; size_t n; bool null; } Value;

static Value next(const uint8_t **at) {
    const uint8_t *p = *at;
    uint64_t len = 0;
    for (int shift = 0;; shift += 7) {
        len |= (uint64_t)(*p & 127) << shift;
        if (*p++ < 128) break;
    }
    Value v = { (const char *)p, len ? (size_t)len - 1 : 0, len == 0 };
    *at = p + v.n;
    return v;
}

static void *room(size_t n, size_t each) {
    void *p = calloc(n ? n : 1, each);
    if (!p) abort();
    return p;
}

// Where every row starts, and where the last one ends.
static size_t *starts(const Result *r) {
    size_t *out = room(r->rows + 1, sizeof *out);
    const uint8_t *base = (const uint8_t *)r->text.data, *p = base;
    for (uint64_t y = 0; y < r->rows; y++) {
        out[y] = (size_t)(p - base);
        for (uint32_t x = 0; x < r->columns; x++) next(&p);
    }
    out[r->rows] = (size_t)(p - base);
    return out;
}

static Value value_in(const Result *r, size_t start, uint32_t column) {
    const uint8_t *p = (const uint8_t *)r->text.data + start;
    for (uint32_t x = 0; x < column; x++) next(&p);
    return next(&p);
}

typedef struct { Value v; long double n; uint32_t row, tie; bool number; } Key;

static int by_text(Value a, Value b) {
    size_t n = a.n < b.n ? a.n : b.n;
    int c = strncasecmp(a.p, b.p, n);
    if (c) return c;
    if (a.n != b.n) return a.n < b.n ? -1 : 1;
    return memcmp(a.p, b.p, n);
}

// Empty values come last both ways, and equal ones keep their places.
static int compare(const Key *a, const Key *b, bool down) {
    if (a->v.null != b->v.null) return a->v.null ? 1 : -1;
    int c = 0;
    if (!a->v.null) c = a->number && b->number ? (a->n > b->n) - (a->n < b->n) : a->number != b->number ? (a->number ? -1 : 1) : by_text(a->v, b->v);
    if (c) return down ? -c : c;
    return (a->tie > b->tie) - (a->tie < b->tie);
}
static int up(const void *a, const void *b) { return compare(a, b, false); }
static int down(const void *a, const void *b) { return compare(a, b, true); }

// `how` is 0 for the order they came in, 1 for up and 2 for down. With 4 on top equal rows stay as they are now,
// so sorting by one column after another ends with the most important one.
void bql_sort(uint64_t handle, uint32_t column, uint32_t how, uint32_t numbers) {
    Result *r = (Result *)(uintptr_t)handle;
    bool stay = how & 4;
    how &= 3;
    if (!r || r->rows < 2 || r->rows > UINT32_MAX || column >= r->columns || (!how && !r->order)) return;
    size_t *at = starts(r);
    Key *keys = room(r->rows, sizeof *keys);
    for (uint32_t y = 0; y < r->rows; y++) {
        // Ties and the first order go by where a row stood when it came.
        Key *k = &keys[y];
        k->row = r->order ? r->order[y] : y;
        k->tie = stay ? y : k->row;
        if (!how) { k->number = true; k->n = k->row; continue; }
        k->v = value_in(r, at[y], column);
        if (numbers && !k->v.null) {
            char text[128], *end = text;
            size_t n = 0;
            for (size_t i = 0; i < k->v.n && n < sizeof text - 1; i++) if (k->v.p[i] != ',' && k->v.p[i] != '$') text[n++] = k->v.p[i];
            text[n] = 0;
            k->n = strtold(text, &end);
            k->number = end != text;
        }
    }
    // Which place each row has now, by where it stood when it came.
    uint32_t *now = room(r->rows, sizeof *now);
    for (uint32_t y = 0; y < r->rows; y++) now[keys[y].row] = y;
    qsort(keys, r->rows, sizeof *keys, how == 2 ? down : up);
    Buf old = r->text;
    uint32_t *order = room(r->rows, sizeof *order);
    uint64_t rows = r->rows;
    r->text = (Buf){ 0 };
    r->rows = 0;
    bool cut = r->truncated;
    for (uint64_t k = 0; k < rows; k++) {
        order[k] = keys[k].row;
        const uint8_t *p = (const uint8_t *)old.data + at[now[keys[k].row]];
        for (uint32_t x = 0; x < r->columns; x++) { Value v = next(&p); result_value(r, v.p, v.n, v.null); }
    }
    r->truncated = cut;
    free(r->order);
    r->order = order;
    free(old.data);
    free(now);
    free(keys);
    free(at);
}

// Puts the columns of an answer in another order. `list` says for each new place which column comes there, and has
// every column once. Returns whether it did.
uint32_t bql_arrange(uint64_t handle, const uint32_t *list, size_t n) {
    Result *r = (Result *)(uintptr_t)handle;
    if (!r || n != r->columns || !n) return 0;
    bool *had = room(n, sizeof *had);
    bool fine = true;
    for (size_t i = 0; i < n && fine; i++) { fine = list[i] < n && !had[list[i]]; if (fine) had[list[i]] = true; }
    free(had);
    if (!fine) return 0;
    size_t slots = n;
#define MOVED(field) do { if (r->field) { void *old = r->field; __typeof__(r->field) new = room(slots, sizeof *new); \
        for (size_t i = 0; i < n; i++) new[i] = r->field[list[i]]; r->field = new; free(old); } } while (0)
    MOVED(names); MOVED(types); MOVED(places); MOVED(type_ids); MOVED(table_ids); MOVED(table_columns); MOVED(veiled);
#undef MOVED
    Buf old = r->text;
    uint64_t rows = r->rows;
    bool cut = r->truncated;
    // What is hidden or blurred was so when it came in.
    __typeof__(r->hides) hides = r->hides;
    uint8_t blurs = r->blurs;
    r->hides = NULL;
    r->blurs = 0;
    r->text = (Buf){ 0 };
    r->rows = 0;
    Value *line = room(n, sizeof *line);
    const uint8_t *p = (const uint8_t *)old.data;
    for (uint64_t y = 0; y < rows; y++) {
        for (size_t x = 0; x < n; x++) line[x] = next(&p);
        for (size_t x = 0; x < n; x++) { Value v = line[list[x]]; result_value(r, v.p, v.n, v.null); }
    }
    r->truncated = cut;
    r->hides = hides;
    r->blurs = blurs;
    free(line);
    free(old.data);
    return 1;
}

static uint64_t hash_row(const Result *r, size_t start, const bool *key) {
    uint64_t h = 1469598103934665603u;
    const uint8_t *p = (const uint8_t *)r->text.data + start;
    for (uint32_t x = 0; x < r->columns; x++) {
        Value v = next(&p);
        if (!key[x]) continue;
        h = (h ^ (v.null ? 2u : 1u)) * 1099511628211u;
        for (size_t i = 0; i < v.n; i++) h = (h ^ (uint8_t)v.p[i]) * 1099511628211u;
    }
    return h ^ h >> 31;
}

static bool equal(Value a, Value b) { return a.null == b.null && a.n == b.n && (a.null || memcmp(a.p, b.p, a.n) == 0); }

static bool same_row(const Result *a, size_t at, const Result *b, size_t bt, const bool *key) {
    const uint8_t *p = (const uint8_t *)a->text.data + at, *q = (const uint8_t *)b->text.data + bt;
    for (uint32_t x = 0; x < a->columns; x++) {
        Value v = next(&p), w = next(&q);
        if (key[x] && !equal(v, w)) return false;
    }
    return true;
}

typedef struct { uint32_t *slot, *link; size_t size; } Map;

static Map mapped(const Result *r, const size_t *at, const bool *key) {
    Map m = { .size = 16 };
    while (m.size < r->rows * 2) m.size *= 2;
    m.slot = room(m.size, sizeof *m.slot);
    m.link = room(r->rows, sizeof *m.link);
    // From the last one, so equal rows are found in the order they stand in.
    for (uint64_t y = r->rows; y-- > 0;) {
        size_t h = hash_row(r, at[y], key) & (m.size - 1);
        m.link[y] = m.slot[h];
        m.slot[h] = (uint32_t)y + 1;
    }
    return m;
}

// Whether no two rows are equal in these columns.
static bool unique(const Result *r, const size_t *at, const bool *key) {
    Map m = mapped(r, at, key);
    bool ok = true;
    for (size_t h = 0; h < m.size && ok; h++)
        for (uint32_t a = m.slot[h]; a && ok; a = m.link[a - 1])
            for (uint32_t b = m.link[a - 1]; b && ok; b = m.link[b - 1]) ok = !same_row(r, at[a - 1], r, at[b - 1], key);
    free(m.slot);
    free(m.link);
    return ok;
}

static void put_row(Result *out, const Result *r, size_t start, const char *state, size_t n) {
    const uint8_t *p = (const uint8_t *)r->text.data + start;
    for (uint32_t x = 0; x < r->columns; x++) { Value v = next(&p); result_value(out, v.p, v.n, v.null); }
    result_value(out, state, n, false);
}

static void put_text(Buf *b, const char *p, size_t n) {
    if (b->len + n > b->cap) {
        b->cap = (b->len + n) * 2 + 64;
        b->data = realloc(b->data, b->cap);
        if (!b->data) abort();
    }
    if (n) memcpy(b->data + b->len, p, n);
    b->len += n;
}

// Puts two answers with the same columns together. One more column at the end says what happened to each row,
// which is nothing, + for a new one, - for one that is gone, or ~ and then the number of each changed column
// with its old value. `keys` names the columns that tell rows apart, one character each. Without any, the
// first columns that do so are used. The later answer belongs to the new one from here on.
uint64_t bql_compare(uint64_t before, uint64_t after, const uint8_t *keys, size_t count, uint32_t only) {
    Result *a = (Result *)(uintptr_t)before, *given = (Result *)(uintptr_t)after;
    if (!a || !given) return after;
    Result *b = given->source ? given->source : given;
    if (a->columns != b->columns || a->rows > UINT32_MAX - 1 || b->rows > UINT32_MAX - 1) return after;
    uint32_t columns = b->columns;
    size_t *at = starts(a), *bt = starts(b);
    bool *key = room(columns, sizeof *key);
    bool named = false;
    for (uint32_t x = 0; x < columns && x < count; x++) if (keys[x] == '1') key[x] = named = true;
    if (!named) {
        for (uint32_t x = 0; x < columns; x++) {
            key[x] = true;
            if (unique(a, at, key) && unique(b, bt, key)) break;
        }
    }
    Map m = mapped(a, at, key);
    // For every new row the old one it was, and for every old row whether it is still there.
    uint32_t *was = room(b->rows, sizeof *was);
    uint32_t *stays = room(a->rows, sizeof *stays);
    for (uint64_t y = 0; y < b->rows; y++) {
        size_t h = hash_row(b, bt[y], key) & (m.size - 1);
        for (uint32_t k = m.slot[h]; k; k = m.link[k - 1]) {
            if (stays[k - 1] || !same_row(a, at[k - 1], b, bt[y], key)) continue;
            was[y] = k;
            stays[k - 1] = (uint32_t)y + 1;
            break;
        }
    }
    // Rows that are gone stand behind the one they stood behind before.
    uint32_t *gone = room(b->rows + 1, sizeof *gone), *tail = room(b->rows + 1, sizeof *tail), *link = room(a->rows, sizeof *link);
    uint32_t last = 0;
    for (uint32_t y = 0; y < a->rows; y++) {
        if (stays[y]) { last = stays[y]; continue; }
        if (tail[last]) link[tail[last] - 1] = y + 1; else gone[last] = y + 1;
        tail[last] = y + 1;
    }
    Result *out = result_new();
    out->session = b->session;
    out->ticket = b->ticket;
    result_columns(out, columns + 1);
    for (uint32_t x = 0; x < columns; x++) {
        out->names[x] = copy_text(b->names[x]);
        out->types[x] = copy_text(b->types[x]);
        out->type_ids[x] = b->type_ids[x];
    }
    out->names[columns] = copy_text("");
    out->types[columns] = copy_text("");
    // How many are new, gone and changed.
    uint64_t counts[3] = { 0 };
    Buf state = { 0 };
    for (uint64_t y = 0; y <= b->rows; y++) {
        if (y) {
            uint32_t old = was[y - 1];
            state.len = 0;
            if (!old) { counts[0]++; put_text(&state, "+", 1); }
            else {
                const uint8_t *p = (const uint8_t *)a->text.data + at[old - 1], *q = (const uint8_t *)b->text.data + bt[y - 1];
                for (uint32_t x = 0; x < columns; x++) {
                    Value v = next(&p), w = next(&q);
                    if (equal(v, w)) continue;
                    char name[24];
                    int n = snprintf(name, sizeof name, "%s\x1f%u\x1e", state.len ? "" : "~", x);
                    put_text(&state, name, (size_t)n);
                    if (v.null) put_text(&state, "null", 4); else put_text(&state, v.p, v.n < 200 ? v.n : 200);
                }
                if (state.len) counts[2]++;
            }
            if (state.len || !only) put_row(out, b, bt[y - 1], state.data, state.len);
        }
        for (uint32_t k = gone[y]; k; k = link[k - 1]) { counts[1]++; put_row(out, a, at[k - 1], "-", 1); }
    }
    char said[96];
    snprintf(said, sizeof said, "%llu %llu %llu", (unsigned long long)counts[0], (unsigned long long)counts[1], (unsigned long long)counts[2]);
    out->command = copy_text(said);
    out->truncated = b->truncated;
    out->source = b;
    if (given != b) { given->source = NULL; result_drop(given); }
    free(state.data); free(gone); free(tail); free(link); free(was); free(stays); free(m.slot); free(m.link); free(key); free(at); free(bt);
    return (uint64_t)(uintptr_t)out;
}

// A second copy of an answer's rows and columns, which belongs to whoever asked for it.
uint64_t bql_copy(uint64_t handle) {
    const Result *r = (const Result *)(uintptr_t)handle;
    if (!r) return 0;
    if (r->source) r = r->source;
    Result *out = result_new();
    result_columns(out, r->columns);
    for (uint32_t x = 0; x < r->columns; x++) {
        out->names[x] = copy_text(r->names[x]);
        out->types[x] = copy_text(r->types[x]);
    }
    out->text.data = room(r->text.len, 1);
    if (r->text.len) memcpy(out->text.data, r->text.data, r->text.len);
    out->text.len = out->text.cap = r->text.len;
    size_t marks = (size_t)((r->rows * r->columns + STEP - 1) / STEP);
    out->marks = room(marks, sizeof *out->marks);
    if (marks) memcpy(out->marks, r->marks, marks * sizeof *out->marks);
    out->marks_cap = marks;
    out->rows = r->rows;
    return (uint64_t)(uintptr_t)out;
}

// Gives back the answer that a comparison was made from, and forgets the comparison.
uint64_t bql_source(uint64_t handle) {
    Result *r = (Result *)(uintptr_t)handle;
    if (!r || !r->source) return handle;
    Result *b = r->source;
    r->source = NULL;
    result_drop(r);
    return (uint64_t)(uintptr_t)b;
}
