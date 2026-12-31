#include "backup.h"
#include "begin.h"
#include "cross.h"
#include "hiding.h"
#include "script.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

enum { MAX_SESSIONS = 512 };
static const size_t MAX_RESULT = 512u << 20;

static pthread_mutex_t all = PTHREAD_MUTEX_INITIALIZER;
static Session *sessions[MAX_SESSIONS];
static uint64_t next_id = 1;
static Result *ready_first, *ready_last;
static int wake_pipe[2] = { -1, -1 };
// The window that is at work, and those that are gone, whose answers nobody reads any more.
static uint32_t at_work;
static bool several;
static uint32_t *gone, gone_count;

char *copy_text(const char *s) {
    if (!s) s = "";
    size_t n = strlen(s) + 1;
    char *out = malloc(n);
    if (!out) abort();
    memcpy(out, s, n);
    return out;
}

static void *must(void *p) {
    if (!p) abort();
    return p;
}

void result_fail(Result *r, uint32_t status, const char *message) {
    r->status = status;
    free(r->error);
    r->error = copy_text(message);
    size_t n = strlen(r->error);
    while (n && (r->error[n - 1] == '\n' || r->error[n - 1] == ' ')) r->error[--n] = 0;
}

static void clear_rows(Result *r) {
    for (uint32_t i = 0; i < r->columns; i++) {
        free(r->names[i]);
        free(r->types[i]);
        free(r->places[i]);
        if (r->called) free(r->called[i]);
    }
    free(r->called);
    r->called = NULL;
    free(r->names);
    free(r->places);
    free(r->types);
    free(r->type_ids);
    free(r->table_ids);
    free(r->table_columns);
    free(r->marks);
    free(r->order);
    free(r->text.data);
    r->order = NULL;
    r->names = r->types = r->places = NULL;
    r->type_ids = r->table_ids = r->table_columns = NULL;
    free(r->veiled);
    r->veiled = NULL;
    r->marks = NULL;
    r->text = (Buf){ 0 };
    r->marks_cap = 0;
    r->rows = 0;
    r->columns = 0;
    r->filled = 0;
    r->truncated = false;
}

void result_called(Result *r, uint32_t column, const char *name) {
    if (!r->called) r->called = must(calloc(r->columns, sizeof *r->called));
    free(r->called[column]);
    r->called[column] = copy_text(name);
}

static void same_names(Result *to, const Result *from) {
    for (uint32_t i = 0; i < from->columns; i++) {
        to->names[i] = copy_text(from->names[i]);
        to->types[i] = copy_text(from->types[i]);
        if (from->called && from->called[i]) result_called(to, i, from->called[i]);
    }
}

void result_columns(Result *r, uint32_t n) {
    clear_rows(r);
    r->columns = n;
    size_t slots = n ? n : 1;
    r->names = must(calloc(slots, sizeof *r->names));
    r->types = must(calloc(slots, sizeof *r->types));
    r->places = must(calloc(slots, sizeof *r->places));
    r->type_ids = must(calloc(slots, sizeof *r->type_ids));
    r->table_ids = must(calloc(slots, sizeof *r->table_ids));
    r->table_columns = must(calloc(slots, sizeof *r->table_columns));
    if (r->flow) flow_columns(r->flow, n);
}


// Which columns stay hidden, as soon as their names are known.
static void veil(Result *r) {
    r->veiled = must(calloc(r->columns ? r->columns : 1, 1));
    for (uint32_t i = 0; i < r->columns; i++) {
        const char *name = r->names[i] ? r->names[i] : "", *place = r->places[i] ? strrchr(r->places[i], '\n') : NULL;
        int kind = r->types[i] ? kind_in(r->types[i], r->flow ? r->flow->engine : 0) : KIND_TEXT;
        bool numbers = kind != KIND_TEXT && kind != KIND_JSON && kind != KIND_NESTED;
        r->veiled[i] = (hidden_name(r->hides, name, strlen(name)) || (place && hidden_name(r->hides, place + 1, strlen(place + 1))) || (kind == KIND_NESTED && r->types[i] && hidden_field(r->hides, r->types[i]))) ? 1 : numbers ? 2 : 0;
        // A column of numbers in a file cannot hold dots.
        if (r->veiled[i] == 1 && r->flow && numbers) r->veiled[i] = 3;
    }
}

// What a database says about an error can have the values of a row in it.
static void quiet(char *text) {
    if (!text) return;
    size_t n = strlen(text);
    for (char *p = text; *p; ) {
        char *from = NULL, *to = NULL;
        if (strncmp(p, ")=(", 3) == 0) { from = p + 3; to = strrchr(from, ')'); }
        else if (strncmp(p, "row contains (", 14) == 0) { from = p + 14; to = strrchr(from, ')'); }
        else if (strncmp(p, "Duplicate entry '", 17) == 0) { from = p + 17; to = strstr(from, "' for key"); }
        // SQL Server: a key that is there already, a text that is too long, and one that is no number or date.
        else if (strncmp(p, "duplicate key value is (", 24) == 0) { from = p + 24; to = strrchr(from, ')'); }
        else if (strncmp(p, "Truncated value: '", 18) == 0) { from = p + 18; to = strrchr(from, '\''); }
        else if (strncmp(p, "char value '", 12) == 0) { from = p + 12; to = strstr(from, "' to data type"); if (!to) to = strstr(from, "' overflowed"); }
        if (!from || !to || to < from) { p++; continue; }
        // Three dots always fit where a value was, or it was shorter than that and tells little.
        size_t wide = (size_t)(to - from), dots = wide < 3 ? wide : 3;
        memset(from, '.', dots);
        memmove(from + dots, to, n - (size_t)(to - text) + 1);
        n -= wide - dots;
        p = from + dots;
    }
}

static void quiet_failure(Result *r) {
    quiet(r->error);
    quiet(r->hint);
    if (r->error && personal_value(r->error, strlen(r->error), true)) { free(r->error); r->error = copy_text("The database refused this. What it says has personal data in it, which is hidden here."); }
    if (r->hint && personal_value(r->hint, strlen(r->hint), true)) { free(r->hint); r->hint = NULL; }
}

// How long the mark is that opens a text at `p`, such as ' or $body$, and 0 when none does.
static size_t opens(const char *p, size_t n, bool both) {
    if (*p == '\'' || (both && *p == '"')) return 1;
    if (*p != '$') return 0;
    size_t i = 1;
    while (i < n && (p[i] == '_' || (p[i] >= 'a' && p[i] <= 'z') || (p[i] >= 'A' && p[i] <= 'Z') || (i > 1 && p[i] >= '0' && p[i] <= '9'))) i++;
    return i < n && p[i] == '$' ? i + 1 : 0;
}

// The same statement with nothing between its quotes. One that was cut short stays open to its end.
static char *blurred(const char *p, size_t n, bool both, size_t *len) {
    if (n && (*p == '{' || *p == '[')) both = false;
    size_t marks = 0;
    for (size_t i = 0; i < n; i++) marks += opens(p + i, n - i, both) != 0;
    char *out = must(malloc(n + marks * sizeof HIDDEN + 1)), *to = out;
    for (size_t i = 0; i < n; ) {
        size_t wide = opens(p + i, n - i, both);
        if (!wide) { *to++ = p[i++]; continue; }
        const char *mark = p + i;
        memcpy(to, mark, wide);
        to += wide;
        for (i += wide; i < n; i++) {
            if (wide == 1 && p[i] == '\\' && i + 1 < n) { i++; continue; }
            if (n - i < wide || memcmp(p + i, mark, wide) != 0) continue;
            if (wide == 1 && i + 1 < n && p[i + 1] == *mark) { i++; continue; }
            break;
        }
        memcpy(to, HIDDEN, sizeof HIDDEN - 1);
        to += sizeof HIDDEN - 1;
        if (i < n) { memcpy(to, mark, wide); to += wide; i += wide; }
    }
    *to = 0;
    *len = (size_t)(to - out);
    return out;
}

// Adds the next value, going along each row and then down. `rows` counts finished rows.
void hex_of(char *to, const void *from, size_t n) {
    static const char signs[] = "0123456789abcdef";
    const uint8_t *p = from;
    for (size_t i = 0; i < n; i++) { to[i * 2] = signs[p[i] >> 4]; to[i * 2 + 1] = signs[p[i] & 15]; }
}

void result_value(Result *r, const char *data, size_t len, bool null) {
    if (r->blurs && !null && (memchr(data, '\'', len) || memchr(data, '$', len) || memchr(data, '"', len))) {
        uint8_t how = r->blurs;
        r->blurs = 0;
        char *text = blurred(data, len, how == 2, &len);
        result_value(r, text, len, false);
        free(text);
        r->blurs = how;
        return;
    }
    if (r->hides && !null) {
        if (!r->veiled) veil(r);
        uint8_t how = r->veiled[r->filled];
        if (how == 3) null = true;
        else if (how == 1 || personal_value(data, len, how != 2) || (!how && hidden_inside(r->hides, data, len))) { data = HIDDEN; len = sizeof HIDDEN - 1; r->raw = false; }
    }
    if (r->flow) { flow_value(r->flow, r, data, len, null); return; }
    size_t at = (size_t)r->rows * r->columns + r->filled;
    if (at % STEP == 0) {
        if (at / STEP == r->marks_cap) {
            r->marks_cap = r->marks_cap ? r->marks_cap * 2 : 64;
            r->marks = must(realloc(r->marks, r->marks_cap * sizeof *r->marks));
        }
        r->marks[at / STEP] = r->text.len;
    }
    // The length takes at most ten bytes.
    if (r->text.len + len + 10 > r->text.cap) {
        size_t cap = r->text.cap ? r->text.cap : 4096;
        while (cap < r->text.len + len + 10) cap *= 2;
        r->text.data = must(realloc(r->text.data, cap));
        r->text.cap = cap;
    }
    // Zero stands for null, so every length is one more. Seven bits go in each byte.
    uint64_t left = null ? 0 : (uint64_t)len + 1;
    for (; left > 127; left >>= 7) r->text.data[r->text.len++] = (char)(left | 128);
    r->text.data[r->text.len++] = (char)left;
    if (len && !null) {
        memcpy(r->text.data + r->text.len, data, len);
        r->text.len += len;
    }
    if (++r->filled == r->columns) {
        r->filled = 0;
        r->rows++;
        if (r->text.len > MAX_RESULT) r->truncated = true;
    }
}

void result_absent(Result *r) {
    r->lacks = r->flow != NULL;
    result_value(r, "", 0, true);
    if (r->flow) return;
    // A zero that takes two bytes instead of one. Everybody else reads a null.
    r->text.data[r->text.len - 1] = (char)128;
    r->text.data[r->text.len++] = 0;
}

bool result_number(const Result *r, uint64_t *out) {
    if (!r->rows || r->text.len < 2) return false;
    // More than 127 bytes are never a number, so the length is the one byte before it.
    size_t n = (uint8_t)r->text.data[0];
    char text[24];
    if (n < 2 || n > sizeof text || n > r->text.len) return false;
    memcpy(text, r->text.data + 1, n - 1);
    text[n - 1] = 0;
    char *end = text;
    if (!isdigit((unsigned char)text[0])) return false;
    uint64_t value = strtoull(text, &end, 10);
    if (*end) return false;
    *out = value;
    return true;
}

// Puts so many values that begin at `p` behind those of an answer. Returns where the next one begins.
static const uint8_t *take_over(Result *a, const uint8_t *p, uint64_t values) {
    for (uint64_t i = 0; i < values; i++) {
        uint64_t len = 0;
        int shift = 0;
        for (;; shift += 7) {
            len |= (uint64_t)(*p & 127) << shift;
            if (*p++ < 128) break;
        }
        if (!len && shift) { result_absent(a); continue; }
        result_value(a, (const char *)p, len ? (size_t)len - 1 : 0, len == 0);
        if (len) p += len - 1;
    }
    return p;
}

// Puts the rows of one answer behind those of another with the same columns. Returns how many there are then.
uint64_t bql_append(uint64_t to, uint64_t from) {
    Result *a = (Result *)(uintptr_t)to;
    const Result *b = (const Result *)(uintptr_t)from;
    if (!a || !b || a->columns != b->columns) return a ? a->rows : 0;
    take_over(a, (const uint8_t *)b->text.data, b->rows * b->columns);
    return a->rows;
}

static const uint8_t *row_end(const uint8_t *p, uint32_t columns) {
    for (uint32_t i = 0; i < columns; i++) {
        uint64_t len = 0;
        int shift = 0;
        for (;; shift += 7) {
            len |= (uint64_t)(*p & 127) << shift;
            if (*p++ < 128) break;
        }
        if (len) p += len - 1;
    }
    return p;
}

typedef struct { uint64_t hash; size_t at, len; uint64_t many; } Seen;

// The place of a row among those that were seen, or an empty one.
static Seen *seen_at(Seen *all, uint64_t mask, const char *base, const uint8_t *row, size_t len) {
    uint64_t hash = 14695981039346656037u;
    for (size_t i = 0; i < len; i++) hash = (hash ^ row[i]) * 1099511628211u;
    for (uint64_t i = hash & mask;; i = (i + 1) & mask) {
        Seen *one = &all[i];
        if (!one->len) { one->hash = hash; return one; }
        if (one->hash == hash && one->len == len && !memcmp(base + one->at, row, len)) return one;
    }
}

// Like `bql_append`, for a table whose rows come in another order every time. The other answer has everything that is here
// already, as far as the table still has it, and more. A row that is there twice stays twice.
uint64_t bql_append_new(uint64_t to, uint64_t from) {
    Result *a = (Result *)(uintptr_t)to;
    const Result *b = (const Result *)(uintptr_t)from;
    if (!a || !b || a == b || a->columns != b->columns || !a->columns) return a ? a->rows : 0;
    uint64_t room = 16;
    while (room < a->rows * 2) room *= 2;
    Seen *all = must(calloc(room, sizeof *all));
    // The text of `a` moves while it grows, so what was seen is compared with a copy of it.
    char *old = must(malloc(a->text.len + 1));
    memcpy(old, a->text.data ? a->text.data : "", a->text.len);
    const uint8_t *p = (const uint8_t *)old;
    for (uint64_t row = 0; row < a->rows; row++) {
        const uint8_t *end = row_end(p, a->columns);
        Seen *one = seen_at(all, room - 1, old, p, (size_t)(end - p));
        if (!one->len) { one->at = (size_t)((const char *)p - old); one->len = (size_t)(end - p); }
        one->many++;
        p = end;
    }
    p = (const uint8_t *)b->text.data;
    for (uint64_t row = 0; row < b->rows; row++) {
        const uint8_t *end = row_end(p, b->columns);
        Seen *one = seen_at(all, room - 1, old, p, (size_t)(end - p));
        if (one->len && one->many) one->many--; else take_over(a, p, b->columns);
        p = end;
    }
    free(all);
    free(old);
    return a->rows;
}

// Puts the rows of another answer before the first one. The other one is left with nothing of use.
uint64_t bql_prepend(uint64_t to, uint64_t from) {
    Result *a = (Result *)(uintptr_t)to, *b = (Result *)(uintptr_t)from;
    if (!a || !b || a == b || a->columns != b->columns || a->order || b->order) return a ? a->rows : 0;
    bql_append(from, to);
    Buf text = a->text;
    uint64_t *marks = a->marks, rows = a->rows;
    size_t cap = a->marks_cap;
    a->text = b->text; a->marks = b->marks; a->marks_cap = b->marks_cap; a->rows = b->rows;
    b->text = text; b->marks = marks; b->marks_cap = cap; b->rows = rows;
    return a->rows;
}

// Turns the rows around, for what was read from the end of a table.
void bql_reverse(uint64_t handle) {
    Result *r = (Result *)(uintptr_t)handle;
    if (!r || r->rows < 2 || !r->columns || r->order) return;
    size_t *starts = must(malloc((r->rows + 1) * sizeof *starts));
    const uint8_t *p = (const uint8_t *)r->text.data;
    for (uint64_t row = 0; row < r->rows; row++) {
        starts[row] = (size_t)((const char *)p - r->text.data);
        for (uint32_t i = 0; i < r->columns; i++) {
            uint64_t len = 0;
            for (int shift = 0;; shift += 7) {
                len |= (uint64_t)(*p & 127) << shift;
                if (*p++ < 128) break;
            }
            if (len) p += len - 1;
        }
    }
    starts[r->rows] = (size_t)((const char *)p - r->text.data);
    char *next = must(malloc(r->text.cap));
    size_t at = 0;
    for (uint64_t row = r->rows; row-- > 0;) {
        size_t size = starts[row + 1] - starts[row];
        memcpy(next + at, r->text.data + starts[row], size);
        at += size;
    }
    free(starts);
    free(r->text.data);
    r->text.data = next;
    r->text.len = at;
    // The marks stand in the same order, at other places.
    p = (const uint8_t *)next;
    for (uint64_t i = 0; i < r->rows * r->columns; i++) {
        if (i % STEP == 0) r->marks[i / STEP] = (size_t)((const char *)p - next);
        uint64_t len = 0;
        for (int shift = 0;; shift += 7) {
            len |= (uint64_t)(*p & 127) << shift;
            if (*p++ < 128) break;
        }
        if (len) p += len - 1;
    }
}

static void free_result(Result *r) {
    if (r->source) free_result(r->source);
    clear_rows(r);
    free(r->error);
    free(r->code);
    free(r->hint);
    free(r->command);
    free(r);
}

void result_drop(Result *r) { free_result(r); }
Result *result_new(void) { return must(calloc(1, sizeof(Result))); }

static void free_request(Request *q) {
    if (!q) return;
    // Whatever became of it, nobody waits for rows that were to go through here.
    if (q->load) for (uint32_t i = 0; i < q->statements; i++) cross_done(q->list[i].sql);
    for (uint32_t i = 0; i < q->statements; i++) { free(q->list[i].values); free(q->list[i].sizes); }
    free(q->list);
    free(q->block);
    free(q->hides);
    flow_free(q->flow);
    free(q);
}

// The caller holds `all`.
static bool is_gone(uint32_t window) {
    for (uint32_t i = 0; i < gone_count; i++) if (gone[i] == window) return true;
    return false;
}

static void deliver(Result *r) {
    pthread_mutex_lock(&all);
    if (is_gone(r->window)) { pthread_mutex_unlock(&all); free_result(r); return; }
    if (ready_last) ready_last->next = r; else ready_first = r;
    ready_last = r;
    int fd = wake_pipe[1];
    pthread_mutex_unlock(&all);
    ssize_t ignored = write(fd, "!", 1);
    (void)ignored;
}

// Something else than an answer of a database is there for the window to see.
void session_wake(void) {
    ssize_t ignored = write(wake_pipe[1], "!", 1);
    (void)ignored;
}

static uint64_t now_micros(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
}

// As if nothing had gone wrong yet.
void result_forget(Result *r) {
    free(r->error);
    free(r->code);
    free(r->hint);
    r->error = r->code = r->hint = NULL;
    r->status = BQL_OK;
    r->position = 0;
    r->part = 0;
}

void result_step(Session *s, Request *q, Result *r, uint32_t i) { if (q->flags & BQL_EACH && i + 1 < q->statements) result_piece(s, q, r, i); }

void result_piece(Session *s, Request *q, Result *r, uint32_t i) {
    Result *out = must(malloc(sizeof *out));
    *out = *r;
    *r = (Result){ .session = s->id, .ticket = q->ticket, .hides = q->hides, .part = r->part + 1 };
    if (out->hides) quiet_failure(out);
    out->hides = NULL;
    out->more = true;
    out->open = s->open;
    out->failed_at = i;
    uint64_t now = now_micros();
    out->micros = now - s->began;
    s->began = now;
    pthread_mutex_lock(&s->lock);
    bool closing = s->closing;
    pthread_mutex_unlock(&s->lock);
    out->window = s->window;
    if (closing) free_result(out); else deliver(out);
}

void result_more(Session *s, Request *q, Result *r, uint32_t i) {
    enum { MOST = 1000 };
    if (r->part < MOST - 1) { result_piece(s, q, r, i); return; }
    if (r->part < MOST) session_note(s, 'w', "This gave more than 1,000 answers. The first 999 and the last one are kept.");
    r->part = MOST;
}

void result_undone(Session *s, Result *r) {
    s->open = false;
    result_fail(r, BQL_LOST, "The connection was lost, so nothing was kept that was not committed.");
}

// Work that has to be done before the program ends.
static uint32_t unfinished;
static pthread_cond_t all_finished = PTHREAD_COND_INITIALIZER;

static void one_finished(void) {
    pthread_mutex_lock(&all);
    unfinished--;
    pthread_cond_broadcast(&all_finished);
    pthread_mutex_unlock(&all);
}

static pthread_cond_t limits_changed = PTHREAD_COND_INITIALIZER;
static void start_cancel(Session *s);

// Stops statements that have had their time. It sleeps while none of them has a limit.
static void *limits_main(void *arg) {
    (void)arg;
    pthread_mutex_lock(&all);
    for (;;) {
        uint64_t now = now_micros(), next = 0;
        for (int i = 0; i < MAX_SESSIONS; i++) {
            Session *s = sessions[i];
            if (!s) continue;
            pthread_mutex_lock(&s->lock);
            if (s->busy && s->until && !s->cancelled) {
                if (now >= s->until) { s->overdue = true; start_cancel(s); }
                else if (!next || s->until < next) next = s->until;
            }
            pthread_mutex_unlock(&s->lock);
        }
        if (!next) { pthread_cond_wait(&limits_changed, &all); continue; }
        struct timespec at;
        clock_gettime(CLOCK_REALTIME, &at);
        uint64_t left = next - now + 1000;
        at.tv_sec += (time_t)(left / 1000000);
        at.tv_nsec += (long)(left % 1000000) * 1000;
        if (at.tv_nsec >= 1000000000) { at.tv_sec++; at.tv_nsec -= 1000000000; }
        pthread_cond_timedwait(&limits_changed, &all, &at);
    }
    return NULL;
}

// Only what reads is ever stopped. Half an index or half an import helps nobody.
static void limit(Session *s, const Request *q) {
    if (!s->most || !(q->flags & BQL_READ_ONLY) || q->flags & BQL_OURS || q->flow || q->load || q->backup) return;
    pthread_mutex_lock(&s->lock);
    s->until = now_micros() + s->most;
    pthread_mutex_unlock(&s->lock);
    pthread_mutex_lock(&all);
    static bool runs;
    if (!runs) {
        pthread_t thread;
        runs = pthread_create(&thread, NULL, limits_main, NULL) == 0;
        if (runs) pthread_detach(thread);
    }
    pthread_cond_signal(&limits_changed);
    pthread_mutex_unlock(&all);
}

static void say_limit(const Session *s, Result *r) {
    uint64_t seconds = s->most / 1000000;
    bool minutes = seconds >= 60 && seconds % 60 == 0;
    unsigned long long many = minutes ? seconds / 60 : seconds;
    char why[120];
    snprintf(why, sizeof why, "Stopped after %llu %s%s, the limit on the Session page of this connection.", many, minutes ? "minute" : "second", many == 1 ? "" : "s");
    result_fail(r, BQL_ERROR, why);
    free(r->code);
    r->code = copy_text("limit");
}

// Waits for work, with the lock held. A connection that nobody has used for long is closed meanwhile, and the next
// request opens it again. One with an open transaction stays.
static void wait_for_work(Session *s) {
    while (!s->first && !s->closing) {
        // ClickHouse forgets after an hour what was set in a session, so it begins again before that.
        uint32_t rest = s->start && s->engine == &clickhouse_engine && (!s->rest || s->rest > 3000) ? 3000 : s->rest;
        if (!rest || !s->conn || s->open) { pthread_cond_wait(&s->wake, &s->lock); continue; }
        struct timespec until;
        clock_gettime(CLOCK_REALTIME, &until);
        until.tv_sec += rest;
        int why = 0;
        while (!s->first && !s->closing && why != ETIMEDOUT) why = pthread_cond_timedwait(&s->wake, &s->lock, &until);
        if (s->first || s->closing) return;
        pthread_mutex_unlock(&s->lock);
        s->engine->close(s);
        pthread_mutex_lock(&s->lock);
    }
}

static void no_failure(Result *r) {
    free(r->error); free(r->code); free(r->hint);
    r->error = r->code = r->hint = NULL;
    r->status = BQL_OK;
}

// ssh takes the connection before it knows whether anybody is there, and then hangs up. What the engines say about that
// sounds like trouble in the server.
static void explain_far_side(const Session *s, Result *r) {
    if (!s->ssh || !*s->ssh || !r->error || s->cancelled) return;
    const char *hung_up[] = { "server closed the connection unexpectedly", "The server hung up", "Could not start an encrypted connection. unexpected eof while reading", "The connection to the server was lost", "The server did not answer the way" };
    for (size_t i = 0; i < sizeof hung_up / sizeof *hung_up; i++) {
        if (!strstr(r->error, hung_up[i])) continue;
        result_fail(r, BQL_LOST, "SSH works, but no database answers behind it. Check host and port, as the SSH server sees them.");
        return;
    }
}

bool session_open(Session *s, Result *r) {
    pthread_mutex_lock(&s->lock);
    s->turn++;
    pthread_mutex_unlock(&s->lock);
    for (bool again = false; ; again = true) {
        bool kept = false;
        if (s->asks) {
            char *password = command_password(s, s->asks, again, &kept, r);
            if (!password) return false;
            for (volatile char *p = s->password; *p; p++) *p = 0;
            free(s->password);
            s->password = password;
        }
        if (s->engine->open(s, r)) break;
        explain_far_side(s, r);
        // A password for a short time may have run out since the last session got it.
        if (again || !kept || !r->code || (strcmp(r->code, "28P01") && strcmp(r->code, "password"))) return false;
        no_failure(r);
    }
    if (!s->start || s->starting) return true;
    s->starting = true;
    Result *own = must(calloc(1, sizeof *own));
    s->engine->run(s, s->start, own);
    s->starting = false;
    bool ok = own->status == BQL_OK && s->conn && !s->open;
    if (!ok) {
        char why[1500];
        snprintf(why, sizeof why, "What runs after connecting did not work. %.1300s", own->error ? own->error : s->open ? "It leaves a transaction open." : "The connection is gone.");
        result_fail(r, BQL_LOST, why);
        free(r->code);
        r->code = copy_text("start");
        s->open = false;
        if (s->conn) s->engine->close(s);
    }
    free_result(own);
    return ok;
}

// Blood's Kind.number also includes jobs that do not talk to databases.
static char speaks(uint32_t kind) {
    return kind == 12 ? 't' : kind == 14 ? 'r' : kind == 15 ? 'd' : kind < 5 ? "pskmc"[kind] : 'p';
}

// Seconds that go on while the computer sleeps.
static int64_t seconds_awake_or_not(void) {
    struct timespec t;
#ifdef CLOCK_BOOTTIME
    clock_gettime(CLOCK_BOOTTIME, &t);
#else
    clock_gettime(CLOCK_MONOTONIC, &t);
#endif
    return t.tv_sec;
}

typedef struct { Session *s; uint32_t turn; bool over; pthread_cond_t done; } Doubt;

static void *doubt_main(void *arg) {
    Doubt *d = arg;
    Session *s = d->s;
    struct timespec until;
    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_sec += 3;
    pthread_mutex_lock(&s->lock);
    for (int why = 0; !d->over && why != ETIMEDOUT; ) why = pthread_cond_timedwait(&d->done, &s->lock, &until);
    if (!d->over && s->conn && s->turn == d->turn) s->engine->cut(s);
    pthread_mutex_unlock(&s->lock);
    return NULL;
}

// After a sleep, or in another network, a connection can be gone without a word, and whatever is sent then waits for half
// a minute. So one that rested for long is asked something small first. Without an answer in three seconds it is made
// again, which `run` does by itself for what only reads. False, with the reason in `r`, when that fails as well.
static bool still_there(Session *s, Result *r) {
    Statement one = { .sql = "SELECT 1", .expected = -1 };
    Request q = { .flags = BQL_READ_ONLY | BQL_OURS, .statements = 1, .list = &one };
    Doubt d = { .s = s, .turn = s->turn, .done = PTHREAD_COND_INITIALIZER };
    pthread_t thread;
    bool minded = pthread_create(&thread, NULL, doubt_main, &d) == 0;
    Result *own = must(calloc(1, sizeof *own));
    s->engine->run(s, &q, own);
    pthread_mutex_lock(&s->lock);
    d.over = true;
    pthread_cond_signal(&d.done);
    pthread_mutex_unlock(&s->lock);
    if (minded) pthread_join(thread, NULL);
    bool there = s->conn != NULL;
    if (!there) {
        result_fail(r, BQL_LOST, own->error ? own->error : "The connection to the server was lost.");
        if (own->code) { free(r->code); r->code = copy_text(own->code); }
    }
    free_result(own);
    return there;
}

static void *session_main(void *arg) {
    Session *s = arg;
    for (;;) {
        pthread_mutex_lock(&s->lock);
        s->busy = false;
        pthread_cond_broadcast(&s->wake);
        wait_for_work(s);
        if (s->closing && !(s->engine->finishes && s->first)) {
            while (s->cancelling) pthread_cond_wait(&s->wake, &s->lock);
            break;
        }
        Request *q = s->first;
        s->first = q->next;
        if (!s->first) s->last = NULL;
        s->busy = true;
        s->running = q->ticket;
        s->cancelled = s->overdue = false;
        s->until = 0;
        pthread_mutex_unlock(&s->lock);

        Result *r = must(calloc(1, sizeof *r));
        r->session = s->id;
        r->ticket = q->ticket;
        r->flow = q->flow;
        s->began = now_micros();
        if (!s->conn && !s->asks && !*s->password && *s->secret) {
            char *kept = keyring_read(s->secret);
            if (kept) { free(s->password); s->password = kept; }
        }
        bool rested = s->conn && !s->open && seconds_awake_or_not() - s->used >= 60 && s->engine != &duck_engine && (s->engine != &sqlite_engine || (s->ssh && *s->ssh));
        if ((!rested || still_there(s, r)) && (s->conn || session_open(s, r))) {
            // An empty request only connects, which is how a connection is tested.
            const char *tells = !q->hides ? NULL : q->backup || q->load ? "Personal data is hidden here, and this would take all of it along. Show it first."
                : q->flow && is_cross(q->flow->path) ? "Personal data is hidden here, so the copy would lack it. Show it first." : NULL;
            for (uint32_t i = 0; i < q->statements && q->hides && !tells && !(q->flags & BQL_LOOKS); i++) tells = gives_away(q->hides, q->list[i].sql, s->engine->speaks);
            r->hides = q->hides;
            s->quiet = q->hides != NULL;
            s->seen_all = 0;
            limit(s, q);
            if (s->listens && !q->flow && !q->load && !q->backup) s->seen_rows = 0;
            r->blurs = !q->hides || !(q->flags & BQL_LOOKS) ? 0 : s->engine->speaks == 'm' ? 2 : 1;
            if (tells) { result_fail(r, BQL_ERROR, tells); r->code = copy_text("HIDDEN"); }
            else if (q->flags & BQL_TRIAL && !(q->flags & BQL_READ_ONLY) && !s->engine->tries) result_fail(r, BQL_ERROR, "This database cannot take a trial back.");
            else if (q->backup) backup_run(s, q, r);
            else if (q->load && q->statements == 1) script_run(s, q, r);
            else if (q->load) load_run(s, q, r);
            else if (q->statements) {
                if (!(q->flags & BQL_READ_ONLY)) { s->stage = 0; s->xid = 0; }
                s->engine->run(s, q, r);
            }
        }
        if (r->hides) quiet_failure(r);
        r->micros = now_micros() - s->began;
        r->open = s->open;
        s->used = seconds_awake_or_not();
        pthread_mutex_lock(&s->lock);
        s->until = 0;
        if (s->overdue && r->status != BQL_OK) say_limit(s, r);
        else if (s->cancelled && r->status != BQL_OK) r->status = BQL_CANCELLED;
        bool closing = s->closing;
        pthread_mutex_unlock(&s->lock);
        if (r->flow) {
            flow_end(r->flow, r);
            r->flow = NULL;
            r->micros = now_micros() - s->began;
        }
        r->hides = NULL;
        r->blurs = 0;
        // A restore that was stopped still has to take away the half it made.
        bool waited = s->engine->finishes || q->backup;
        free_request(q);
        r->window = s->window;
        if (closing) free_result(r); else deliver(r);
        if (waited) one_finished();
    }
    pthread_mutex_unlock(&s->lock);
    if (s->conn) s->engine->close(s);
    while (s->first) {
        Request *q = s->first;
        s->first = q->next;
        if (q->backup && !s->engine->finishes) one_finished();
        free_request(q);
    }
    if (s->password) {
        volatile char *p = s->password;
        while (*p) *p++ = 0;
    }
    free(s->password);
    free(s->target);
    free(s->secret);
    free(s->hides);
    free(s->ssh);
    free(s->ssh_key);
    free(s->ssh_jump);
    free(s->ssh_agent);
    free(s->proxy);
    free(s->proxy_command);
    free(s->server_name);
    free(s->moved_host);
    free(s->moved_port);
    secret_wipe(s->proxy_password);
    secret_wipe(s->key_password);
    free(s->papers);
    free(s->asks);
    if (s->start) free_request(s->start);
    free(s->said.data);
    pthread_mutex_destroy(&s->lock);
    pthread_cond_destroy(&s->wake);
    free(s);
    return NULL;
}

char *copy_bytes(const uint8_t *data, size_t len) {
    char *out = must(malloc(len + 1));
    if (len) memcpy(out, data, len);
    out[len] = 0;
    return out;
}

static Session *find(uint64_t id) {
    for (int i = 0; i < MAX_SESSIONS; i++) {
        if (sessions[i] && sessions[i]->id == id) return sessions[i];
    }
    return NULL;
}

// Returns the readable end of the pipe that wakes the window.
int32_t bql_wake_fd(void) {
    pthread_mutex_lock(&all);
    if (wake_pipe[0] < 0 && pipe(wake_pipe) == 0) {
        for (int i = 0; i < 2; i++) {
            fcntl(wake_pipe[i], F_SETFD, FD_CLOEXEC);
            fcntl(wake_pipe[i], F_SETFL, O_NONBLOCK);
        }
        signal(SIGPIPE, SIG_IGN);
    }
    int fd = wake_pipe[0];
    pthread_mutex_unlock(&all);
    return fd;
}

// `kind` is 0 for PostgreSQL, 1 for SQLite, 2 for the system keyring, 3 for MySQL and
// 4 for ClickHouse. D1 uses 11, SQL Server uses 12, Convex uses 13, Trino uses 14, DuckDB uses 15 and the window for picking a file uses 16. Nothing is contacted until
// the first request. An empty password is looked up in the keyring under `secret`.
uint64_t bql_open(uint32_t kind, const uint8_t *target, size_t target_len, const uint8_t *password, size_t password_len,
                  const uint8_t *secret, size_t secret_len, const uint8_t *ssh, size_t ssh_len, const uint8_t *ssh_key, size_t ssh_key_len) {
    static const Engine *const engines[] = { &pg_engine, &sqlite_engine, &keyring_engine, &mysql_engine, &clickhouse_engine, &timer_engine, &hook_engine, &mail_engine, &door_engine, &mind_engine, &renew_engine, &d1_engine, &sqlserver_engine, &convex_engine, &trino_engine, &duck_engine, &pick_engine };
    if (kind >= sizeof engines / sizeof *engines) return 0;
    bql_wake_fd();
    Session *s = must(calloc(1, sizeof *s));
    s->engine = engines[kind];
    s->window = at_work;
    s->target = copy_bytes(target, target_len);
    s->password = copy_bytes(password, password_len);
    s->secret = copy_bytes(secret, secret_len);
    s->ssh = copy_bytes(ssh, ssh_len);
    s->ssh_key = copy_bytes(ssh_key, ssh_key_len);
    pthread_mutex_init(&s->lock, NULL);
    pthread_cond_init(&s->wake, NULL);
    pthread_mutex_lock(&all);
    int slot = 0;
    while (slot < MAX_SESSIONS && sessions[slot]) slot++;
    if (slot < MAX_SESSIONS) {
        s->id = next_id++;
        sessions[slot] = s;
    }
    pthread_mutex_unlock(&all);
    pthread_t thread;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    // DuckDB plans a query on the thread that asks, and takes more for a deep one than any server does. Only what is used counts.
    pthread_attr_setstacksize(&attr, s->engine == &duck_engine ? 8u << 20 : 512u << 10);
    if (slot == MAX_SESSIONS || pthread_create(&thread, &attr, session_main, s) != 0) {
        pthread_mutex_lock(&all);
        if (slot < MAX_SESSIONS) sessions[slot] = NULL;
        pthread_mutex_unlock(&all);
        free(s->target);
        free(s->password);
        free(s->secret);
        free(s->ssh);
        free(s->ssh_key);
        free(s);
        return 0;
    }
    return s->id;
}

static uint32_t read_u32(const char *p) {
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}

// `block` holds the statements one after another, in little-endian. Each has its length, its SQL
// and a zero byte, how many rows it must change (-1 for any), how many values it takes, and for
// each value its length (-1 for null), its text and a zero byte.
static Request *unpacked(uint64_t ticket, uint32_t statements, const uint8_t *block, size_t len) {
    Request *q = must(calloc(1, sizeof *q));
    q->ticket = ticket;
    q->statements = statements;
    q->block = copy_bytes(block, len);
    q->list = must(calloc(statements ? statements : 1, sizeof *q->list));
    char *p = q->block, *end = q->block + len;
    for (uint32_t i = 0; i < statements; i++) {
        Statement *st = &q->list[i];
        if (end - p < 4) goto bad;
        uint32_t n = read_u32(p);
        p += 4;
        if ((size_t)(end - p) < (size_t)n + 9) goto bad;
        st->sql = p;
        p += n + 1;
        st->expected = (int32_t)read_u32(p);
        st->params = read_u32(p + 4);
        p += 8;
        if (st->params > (size_t)(end - p) / 4) goto bad;
        st->values = must(calloc(st->params ? st->params : 1, sizeof *st->values));
        st->sizes = must(calloc(st->params ? st->params : 1, sizeof *st->sizes));
        for (uint32_t k = 0; k < st->params; k++) {
            if (end - p < 4) goto bad;
            int32_t size = (int32_t)read_u32(p);
            p += 4;
            if (size < 0) continue;
            if ((size_t)(end - p) < (size_t)size + 1) goto bad;
            st->values[k] = p;
            st->sizes[k] = (uint32_t)size;
            p += (size_t)size + 1;
        }
    }
    return q;
bad:
    free_request(q);
    return NULL;
}

// The connections whose personal data somebody asked to see. Sessions that start later show it as well.
static char *shown[16];

static bool is_shown(const char *id) {
    if (!*id) return false;
    for (size_t i = 0; i < sizeof shown / sizeof *shown; i++) if (shown[i] && strcmp(shown[i], id) == 0) return true;
    return false;
}

static uint32_t request(uint64_t id, uint64_t ticket, uint32_t flags, uint64_t max_rows, uint32_t statements, const uint8_t *block, size_t len, Flow *flow, bool load, bool backup) {
    Request *q = unpacked(ticket, statements, block, len);
    if (!q) { if (flow) flow_free(flow); return 0; }
    q->flow = flow;
    q->load = load;
    q->backup = backup;
    q->flags = flags;
    q->max_rows = max_rows;
    pthread_mutex_lock(&all);
    Session *s = find(id);
    if (s) {
        pthread_mutex_lock(&s->lock);
        if (load || backup) s->seen_rows = s->seen_bytes = 0;
        if (s->hides && !(flags & BQL_OURS) && (s->always || !is_shown(s->secret))) q->hides = must(strdup(s->hides));
        if (flow) {
            flow->seen_rows = &s->seen_rows;
            flow->seen_bytes = &s->seen_bytes;
            s->seen_rows = s->seen_bytes = 0;
        }
        if (s->last) s->last->next = q; else s->first = q;
        s->last = q;
        if (s->engine->finishes || backup) unfinished++;
        pthread_cond_broadcast(&s->wake);
        pthread_mutex_unlock(&s->lock);
    }
    pthread_mutex_unlock(&all);
    if (s) return 1;
    free_request(q);
    return 0;
}

// What runs in every session before anything else. With `reads` it may only read.
void bql_begin_with(uint64_t id, uint32_t reads, uint32_t statements, const uint8_t *block, size_t len) {
    Request *q = statements ? unpacked(0, statements, block, len) : NULL;
    if (q) q->flags = reads ? BQL_READ_ONLY : 0;
    pthread_mutex_lock(&all);
    Session *s = find(id);
    if (s) {
        pthread_mutex_lock(&s->lock);
        if (!s->start) { s->start = q; q = NULL; }
        pthread_mutex_unlock(&s->lock);
    }
    pthread_mutex_unlock(&all);
    if (q) free_request(q);
}

// How many milliseconds reading may take, and after how many seconds without work the connection is closed.
void bql_limits(uint64_t id, uint64_t most, uint32_t rest) {
    pthread_mutex_lock(&all);
    Session *s = find(id);
    if (s) {
        pthread_mutex_lock(&s->lock);
        s->most = most * 1000;
        s->rest = rest;
        pthread_mutex_unlock(&s->lock);
    }
    pthread_mutex_unlock(&all);
}

// The command that prints the password.
void bql_password_from(uint64_t id, const uint8_t *command, size_t len) {
    pthread_mutex_lock(&all);
    Session *s = find(id);
    if (s && len) {
        pthread_mutex_lock(&s->lock);
        if (!s->asks) s->asks = copy_bytes(command, len);
        pthread_mutex_unlock(&s->lock);
    }
    pthread_mutex_unlock(&all);
}

// More about the way there, which has to be said before the first request. `what` is 0 for a proxy, 1 for a program that
// makes a tunnel, 2 for the name on the certificate, 3 for the password of the proxy, 4 for the one of the client key, 5 for
// the SSH servers on the way to the last one and 6 for the socket of the SSH agent.
void bql_way(uint64_t id, uint32_t what, const uint8_t *text, size_t len) {
    pthread_mutex_lock(&all);
    Session *s = find(id);
    if (s && len) {
        pthread_mutex_lock(&s->lock);
        char **to = what == 0 ? &s->proxy : what == 1 ? &s->proxy_command : what == 2 ? &s->server_name : what == 3 ? &s->proxy_password : what == 4 ? &s->key_password : what == 5 ? &s->ssh_jump : &s->ssh_agent;
        if (!*to) *to = copy_bytes(text, len);
        pthread_mutex_unlock(&s->lock);
    }
    pthread_mutex_unlock(&all);
}

// How the server of a session showed itself, as the kind of encryption, whom the certificate is for, who signed it and
// when it ends in seconds since 1970, each on a line. Nothing without encryption.
int64_t bql_papers(uint64_t id, uint8_t *out, size_t cap) {
    int64_t n = 0;
    pthread_mutex_lock(&all);
    Session *s = find(id);
    if (s) {
        pthread_mutex_lock(&s->lock);
        if (s->papers) {
            n = (int64_t)strlen(s->papers);
            if ((size_t)n <= cap) memcpy(out, s->papers, (size_t)n);
        }
        pthread_mutex_unlock(&s->lock);
    }
    pthread_mutex_unlock(&all);
    return n;
}

// Hides personal data in everything that is asked for from now on, or shows it when `on` is 0. With 2 it stays hidden
// while a person looks at it elsewhere. `own` holds a person's
// own names, as `hiding.h` reads them.
void bql_hide(uint64_t id, uint32_t on, const uint8_t *own, size_t len) {
    pthread_mutex_lock(&all);
    Session *s = find(id);
    if (s) {
        pthread_mutex_lock(&s->lock);
        free(s->hides);
        s->hides = on & 3 ? copy_bytes(own, len) : NULL;
        s->always = (on & 3) == 2;
        s->agent = on & 4;
        pthread_mutex_unlock(&s->lock);
    }
    pthread_mutex_unlock(&all);
}

// Shows or hides the personal data of one connection, in all of its sessions. Returns whether it is as was asked.
uint32_t bql_unveil(const uint8_t *id, size_t len, uint32_t on) {
    char *name = copy_bytes(id, len);
    pthread_mutex_lock(&all);
    size_t most = sizeof shown / sizeof *shown, at = most;
    for (size_t i = 0; i < most; i++) {
        if (shown[i] && strcmp(shown[i], name) == 0) { free(shown[i]); shown[i] = NULL; }
        if (!shown[i]) at = i;
    }
    bool done = !on;
    if (on && at < most && *name) { shown[at] = name; name = NULL; done = true; }
    pthread_mutex_unlock(&all);
    free(name);
    return done;
}

// Whether a column would be hidden, for the window and for forms.
uint32_t bql_is_hidden(const uint8_t *own, size_t len, const uint8_t *name, size_t name_len) {
    char *names = copy_bytes(own, len);
    bool yes = hidden_name(names, (const char *)name, name_len);
    free(names);
    return yes;
}

// Whether a statement would be refused while things are hidden.
uint32_t bql_gives_away(uint32_t engine, const uint8_t *own, size_t len, const uint8_t *sql, size_t sql_len) {
    char *names = copy_bytes(own, len), *text = copy_bytes(sql, sql_len);
    bool yes = gives_away(names, text, speaks(engine)) != NULL;
    free(names);
    free(text);
    return yes;
}

uint32_t bql_run(uint64_t id, uint64_t ticket, uint32_t flags, uint64_t max_rows, uint32_t statements, const uint8_t *block, size_t len) {
    return request(id, ticket, flags, max_rows, statements, block, len, NULL, false, false);
}

// `look` is the letter between the values of a CSV, or zero for the usual one, and 256 more for one without a header.
static Flow *made(uint32_t form, uint32_t engine, const uint8_t *path, size_t path_len, const uint8_t *name, size_t name_len, const uint32_t *columns, size_t wide,
                  uint32_t look, const uint8_t *head, size_t head_len) {
    char *where = copy_bytes(path, path_len), *table = copy_bytes(name, name_len);
    Flow *f = flow_new(form, speaks(engine), where, table);
    free(where);
    free(table);
    if (!f) return NULL;
    flow_pick(f, columns, wide);
    if (look & 255) f->apart = (char)look;
    f->bare = (look & 256) != 0;
    f->exact = (look & 512) != 0;
    if (head_len) f->head = copy_bytes(head, head_len);
    return f;
}

// Runs one reading statement and writes its rows to `path` while they arrive. `form` is one of the forms in
// `flow.h`, `engine` says whose SQL is written, and `name` is the table for SQL and the sheet for Excel.
uint32_t bql_run_to(uint64_t id, uint64_t ticket, const uint8_t *block, size_t len, uint32_t form, uint32_t engine,
                    const uint8_t *path, size_t path_len, const uint8_t *name, size_t name_len, const uint32_t *columns, size_t wide, uint32_t look, const uint8_t *head, size_t head_len) {
    Flow *flow = made(form, engine, path, path_len, name, name_len, columns, wide, look, head, head_len);
    return flow ? request(id, ticket, BQL_READ_ONLY, 0, 1, block, len, flow, false, false) : 0;
}

// Brings the rows of a file into a table, with the four statements that are described in `load.c`, or runs a file of
// SQL, with one that says which.
uint32_t bql_load(uint64_t id, uint64_t ticket, uint32_t statements, const uint8_t *block, size_t len) {
    return request(id, ticket, 0, 0, statements, block, len, NULL, true, false);
}

// Makes a backup or brings one back, or says which program would.
uint32_t bql_backup(uint64_t id, uint64_t ticket, uint32_t statements, const uint8_t *block, size_t len) {
    return request(id, ticket, 0, 0, statements, block, len, NULL, false, true);
}

static void *look_main(void *arg) {
    Request *q = arg;
    uint64_t began = now_micros();
    Result *r = look_at(&q->list[0]);
    r->ticket = q->ticket;
    r->window = q->window;
    r->micros = now_micros() - began;
    free_request(q);
    deliver(r);
    return NULL;
}

// Looks at a file without any database. The answer comes with session 0.
uint32_t bql_look(uint64_t ticket, const uint8_t *block, size_t len) {
    Request *q = unpacked(ticket, 1, block, len);
    if (!q) return 0;
    q->window = at_work;
    pthread_t thread;
    if (q->list[0].params < 7 || pthread_create(&thread, NULL, look_main, q) != 0) {
        free_request(q);
        return 0;
    }
    pthread_detach(thread);
    return 1;
}

enum { MOST_SAID = 1 << 20 };

// Keeps one message for the window. `veiled` says that nobody can tell what is in it while personal data is hidden.
static void keep_note(Session *s, char level, const char *text, bool veiled) {
    // Nobody can tell what a server puts into its own words.
    static const char *const hidden = "The server said something, which stays hidden together with personal data.";
    pthread_mutex_lock(&s->lock);
    bool first = false;
    veiled = veiled && s->quiet;
    if (s->listens) {
        first = s->said.len == 0 && s->unsaid == 0;
        if (veiled) text = hidden;
        size_t n = strlen(text);
        while (n && (text[n - 1] == '\n' || text[n - 1] == ' ')) n--;
        if (veiled && !first) {}
        else if (s->said.len + n + 3 > MOST_SAID) s->unsaid++;
        else {
            if (s->said.len + n + 3 > s->said.cap) {
                s->said.cap = (s->said.len + n + 3) * 2;
                s->said.data = must(realloc(s->said.data, s->said.cap));
            }
            s->said.data[s->said.len++] = level;
            // The mark between two of them must not come from the server.
            for (size_t i = 0; i < n; i++) s->said.data[s->said.len++] = text[i] == 0x1e ? ' ' : text[i];
            s->said.data[s->said.len++] = 0x1e;
        }
    }
    pthread_mutex_unlock(&s->lock);
    // The window reads all of it at once, so it is only told about the first.
    if (first) session_wake();
}

void session_note(Session *s, char level, const char *text) { keep_note(s, level, text, true); }
void session_signal(Session *s, char level, const char *text) { keep_note(s, level, text, false); }

// From now on what the server says is kept for `bql_said`.
void bql_listen(uint64_t id, uint32_t on) {
    pthread_mutex_lock(&all);
    Session *s = find(id);
    if (s) {
        pthread_mutex_lock(&s->lock);
        s->listens = on != 0;
        pthread_mutex_unlock(&s->lock);
    }
    pthread_mutex_unlock(&all);
}

// What the server said since the last time. It is only forgotten here when all of it fits.
int64_t bql_said(uint64_t id, uint8_t *out, size_t cap) {
    int64_t n = 0;
    pthread_mutex_lock(&all);
    Session *s = find(id);
    if (s) {
        pthread_mutex_lock(&s->lock);
        char more[80] = "";
        if (s->unsaid) snprintf(more, sizeof more, "i%llu more did not fit here.\x1e", (unsigned long long)s->unsaid);
        n = (int64_t)(s->said.len + strlen(more));
        if (n && (size_t)n <= cap) {
            if (s->said.len) memcpy(out, s->said.data, s->said.len);
            memcpy(out + s->said.len, more, strlen(more));
            s->said.len = 0;
            s->unsaid = 0;
        } else if (cap > 256) {
            // It grew since somebody asked how long it is. Whole ones go out, and the rest waits.
            size_t fits = cap < s->said.len ? cap : s->said.len;
            while (fits && s->said.data[fits - 1] != 0x1e) fits--;
            if (fits) memcpy(out, s->said.data, fits);
            memmove(s->said.data, s->said.data + fits, s->said.len - fits);
            s->said.len -= fits;
            n = (int64_t)fits;
        }
        pthread_mutex_unlock(&s->lock);
    }
    pthread_mutex_unlock(&all);
    return n;
}

// How many rows and bytes a file has so far.
uint64_t bql_seen(uint64_t id, uint32_t what) {
    pthread_mutex_lock(&all);
    Session *s = find(id);
    uint64_t n = !s ? 0 : what == 5 ? s->xid : what == 4 ? s->stage : what == 3 ? s->number : what == 2 ? s->seen_all : what ? s->seen_bytes : s->seen_rows;
    pthread_mutex_unlock(&all);
    return n;
}

// Reads one row of an answer. A length of -1 is a null.
typedef struct { const char *p; int64_t n; bool lacks; } Spot;

static void row_at(const Result *a, uint64_t row, Spot *spots) {
    size_t at = (size_t)row * a->columns, skip = at % STEP;
    const uint8_t *p = (const uint8_t *)a->text.data + a->marks[at / STEP];
    for (size_t k = 0; k < skip + a->columns; k++) {
        uint64_t len = 0;
        int shift = 0;
        for (;; shift += 7) { len |= (uint64_t)(*p & 127) << shift; if (*p++ < 128) break; }
        if (k >= skip) spots[k - skip] = (Spot){ (const char *)p, (int64_t)len - 1, !len && shift };
        if (len) p += len - 1;
    }
}

// Sends rows of an answer into the flow of another one.
static void pour(const Result *a, Result *r, const uint64_t *rows, uint64_t many) {
    Flow *f = r->flow;
    r->documents = a->documents;
    result_columns(r, a->columns);
    same_names(r, a);
    Spot *spots = must(calloc(a->columns ? a->columns : 1, sizeof *spots));
    for (uint64_t y = 0; y < many && !f->problem; y++) {
        uint64_t row = rows ? rows[y] : y;
        if (row >= a->rows) continue;
        row_at(a, row, spots);
        for (uint32_t i = 0; i < a->columns; i++) {
            Spot *s = &spots[i];
            // Keep binary literals in the dialect that wrote them.
            r->raw = s->n > 1 && kind_in(r->types[i], f->engine) == KIND_BYTES && (((f->engine == 'm' || f->engine == 't') && s->p[0] == '0' && s->p[1] == 'x') || (f->engine == 's' && s->p[0] == 'x' && s->p[1] == '\''));
            r->lacks = s->lacks;
            result_value(r, s->p, s->n < 0 ? 0 : (size_t)s->n, s->n < 0);
        }
    }
    free(spots);
}

// Shows how the first rows would be written, and returns how long that is. Only for the forms that are text.
int64_t bql_preview(uint64_t handle, uint32_t form, uint32_t engine, const uint8_t *name, size_t name_len, uint64_t from, uint64_t many,
                    const uint32_t *columns, size_t wide, uint32_t look, uint8_t *out, size_t room) {
    const Result *a = (const Result *)(uintptr_t)handle;
    if (!a || !a->columns || form >= FORM_EXCEL) return 0;
    Flow *f = made(form, engine, NULL, 0, name, name_len, columns, wide, look, NULL, 0);
    f->shown = true;
    Result *r = result_new();
    r->flow = f;
    uint64_t rows[64];
    if (many > 64) many = 64;
    for (uint64_t i = 0; i < many; i++) rows[i] = from + i;
    pour(a, r, rows, many);
    flow_show(f, r);
    size_t n = f->out.len < room ? f->out.len : room;
    if (n) memcpy(out, f->out.data, n);
    int64_t all = (int64_t)f->out.len;
    r->flow = NULL;
    free_result(r);
    flow_free(f);
    return all;
}

typedef struct { Result *from, *out; Flow *flow; uint64_t *rows, many; } Writing;

static void *writing_main(void *arg) {
    Writing *w = arg;
    Result *r = w->out, *a = w->from;
    uint64_t began = now_micros();
    r->flow = w->flow;
    pour(a, r, w->rows, w->many);
    flow_end(w->flow, r);
    r->flow = NULL;
    r->micros = now_micros() - began;
    flow_free(w->flow);
    free_result(a);
    free(w->rows);
    free(w);
    deliver(r);
    return NULL;
}

// Writes rows that are here already. No `rows` means all of them. The answer comes with session 0.
uint32_t bql_write(uint64_t handle, uint64_t ticket, uint32_t form, uint32_t engine, const uint8_t *path, size_t path_len, const uint8_t *name, size_t name_len,
                   const uint64_t *rows, size_t many, const uint32_t *columns, size_t wide, uint32_t look, const uint8_t *head, size_t head_len) {
    const Result *a = (const Result *)(uintptr_t)handle;
    if (!a || !a->columns) return 0;
    Writing *w = must(calloc(1, sizeof *w));
    w->flow = made(form, engine, path, path_len, name, name_len, columns, wide, look, head, head_len);
    if (!w->flow) { free(w); return 0; }
    // A copy, since the rows may be sorted or closed while the file is written.
    w->from = result_new();
    result_columns(w->from, a->columns);
    same_names(w->from, a);
    w->from->documents = a->documents;
    w->from->rows = a->rows;
    size_t marks = ((size_t)a->rows * a->columns + STEP - 1) / STEP;
    w->from->text = (Buf){ must(malloc(a->text.len + 1)), a->text.len, a->text.len + 1 };
    w->from->marks = must(malloc((marks + 1) * sizeof *a->marks));
    if (a->text.len) memcpy(w->from->text.data, a->text.data, a->text.len);
    if (marks) memcpy(w->from->marks, a->marks, marks * sizeof *a->marks);
    w->many = many ? many : a->rows;
    if (many) { w->rows = must(malloc(many * sizeof *rows)); memcpy(w->rows, rows, many * sizeof *rows); }
    w->out = result_new();
    w->out->ticket = ticket;
    w->out->window = at_work;
    pthread_t thread;
    if (pthread_create(&thread, NULL, writing_main, w) != 0) {
        flow_free(w->flow);
        free_result(w->from);
        free_result(w->out);
        free(w->rows);
        free(w);
        return 0;
    }
    pthread_detach(thread);
    return 1;
}

static void *cancel_main(void *arg) {
    Session *s = arg;
    // The session's lock is held for the whole cancel, so it cannot be freed or start other work.
    pthread_mutex_lock(&s->lock);
    uint64_t ticket = s->running;
    long pause = 20000000;
    while (s->busy && s->cancelled && s->running == ticket) {
        if (s->conn) s->engine->cancel(s);
        // A server forgets a stop that arrives before the statement does, so it is asked again until it is over.
        struct timespec until;
        clock_gettime(CLOCK_REALTIME, &until);
        until.tv_nsec += pause;
        if (pause < 300000000) pause *= 2;
        if (until.tv_nsec >= 1000000000) { until.tv_nsec -= 1000000000; until.tv_sec++; }
        pthread_cond_timedwait(&s->wake, &s->lock, &until);
    }
    s->cancelling--;
    pthread_cond_broadcast(&s->wake);
    pthread_mutex_unlock(&s->lock);
    return NULL;
}

// The caller holds the session's lock.
static void start_cancel(Session *s) {
    pthread_t thread;
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&attr, 256u << 10);
    s->cancelled = true;
    s->cancelling++;
    if (pthread_create(&thread, &attr, cancel_main, s) != 0) {
        s->cancelled = false;
        s->cancelling--;
    }
    pthread_attr_destroy(&attr);
}

// Stops `ticket`, whether it is running or still waiting its turn.
void bql_cancel(uint64_t id, uint64_t ticket) {
    Request *dropped = NULL;
    uint32_t window = 0;
    pthread_mutex_lock(&all);
    Session *s = find(id);
    if (s) {
        window = s->window;
        pthread_mutex_lock(&s->lock);
        if (s->busy && s->running == ticket) {
            start_cancel(s);
        } else {
            Request **at = &s->first, *before = NULL;
            while (*at && (*at)->ticket != ticket) { before = *at; at = &(*at)->next; }
            if (*at) {
                dropped = *at;
                *at = dropped->next;
                if (s->last == dropped) s->last = before;
            }
        }
        pthread_mutex_unlock(&s->lock);
    }
    pthread_mutex_unlock(&all);
    if (dropped) {
        Result *r = must(calloc(1, sizeof *r));
        r->session = id;
        r->ticket = ticket;
        r->window = window;
        result_fail(r, BQL_CANCELLED, "Stopped before it started.");
        free_request(dropped);
        deliver(r);
    }
}

// Forgets the session. Its thread stops whatever it is doing and frees everything.
void bql_close(uint64_t id) {
    pthread_mutex_lock(&all);
    Session *s = NULL;
    for (int i = 0; i < MAX_SESSIONS; i++) {
        if (sessions[i] && sessions[i]->id == id) {
            s = sessions[i];
            sessions[i] = NULL;
        }
    }
    pthread_mutex_unlock(&all);
    if (!s) return;
    pthread_mutex_lock(&s->lock);
    s->closing = true;
    if (s->busy && !s->engine->finishes) start_cancel(s);
    pthread_cond_broadcast(&s->wake);
    pthread_mutex_unlock(&s->lock);
}

// Waits until everything is finished that must not be lost. A busy server can take many seconds to let go of a stopped
// restore, whose half database is dropped after that.
void bql_finish(void) {
    struct timespec until;
    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_sec += 60;
    pthread_mutex_lock(&all);
    while (unfinished && pthread_cond_timedwait(&all_finished, &all, &until) == 0) {}
    pthread_mutex_unlock(&all);
}

// Blood holds results as plain numbers.
static Result *held(uint64_t handle) { return (Result *)(uintptr_t)handle; }

// Empties the pipe before the windows look, so what comes while they do wakes them again.
void bql_woken(void) {
    char junk[64];
    while (read(wake_pipe[0], junk, sizeof junk) > 0) {}
}

// Which window is at work from now on. Sessions it opens and files it reads or writes belong to it.
void bql_window(uint32_t window) {
    pthread_mutex_lock(&all);
    at_work = window;
    if (window > 1) several = true;
    pthread_mutex_unlock(&all);
}

uint32_t window_at_work(void) {
    pthread_mutex_lock(&all);
    uint32_t window = at_work;
    pthread_mutex_unlock(&all);
    return window;
}

// Hands a session over to another window, with the answers that are ready.
void bql_give(uint64_t id, uint32_t window) {
    pthread_mutex_lock(&all);
    Session *s = find(id);
    if (s) s->window = window;
    for (Result *r = ready_first; r; r = r->next) if (r->session == id && id) r->window = window;
    pthread_mutex_unlock(&all);
    session_wake();
}

// The window is gone, and with it everybody who would read its answers.
void bql_window_gone(uint32_t window) {
    Result *drop = NULL;
    pthread_mutex_lock(&all);
    gone = must(realloc(gone, (gone_count + 1) * sizeof *gone));
    gone[gone_count++] = window;
    ready_last = NULL;
    for (Result **at = &ready_first; *at;) {
        Result *r = *at;
        if (r->window != window) { ready_last = r; at = &r->next; continue; }
        *at = r->next;
        r->next = drop;
        drop = r;
    }
    pthread_mutex_unlock(&all);
    while (drop) { Result *next = drop->next; free_result(drop); drop = next; }
}

// Takes the next finished result of the window at work, or zero. The caller frees it. With several windows none of them
// may empty the pipe here, since what is in it may be for another one.
uint64_t bql_take(void) {
    char junk[64];
    pthread_mutex_lock(&all);
    Result **at = &ready_first, *before = NULL;
    while (*at && (*at)->window != at_work) { before = *at; at = &(*at)->next; }
    Result *r = *at;
    if (r) {
        *at = r->next;
        if (ready_last == r) ready_last = before;
        r->next = NULL;
    } else if (!several) {
        while (read(wake_pipe[0], junk, sizeof junk) > 0) {}
    }
    pthread_mutex_unlock(&all);
    return (uint64_t)(uintptr_t)r;
}

// Sleeps until a result may be ready, for at most `ms`. The window uses the pipe instead.
void bql_wait(uint32_t ms) {
    struct pollfd p = { .fd = wake_pipe[0], .events = POLLIN };
    poll(&p, 1, (int)ms);
}

void bql_free(uint64_t handle) { if (handle) free_result(held(handle)); }

// What a number about the result means is in db.blood, beside the call.
uint64_t bql_number(uint64_t handle, uint32_t what) {
    const Result *r = held(handle);
    switch (what) {
    case 0: return r->session;
    case 1: return r->ticket;
    case 2: return r->status;
    case 3: return r->columns;
    case 4: return r->rows;
    case 5: return r->affected;
    case 6: return r->micros;
    case 7: return r->truncated;
    case 8: return r->failed_at;
    case 9: return r->position;
    case 11: return r->more;
    case 12: return r->open;
    case 13: return r->written;
    case 15: return r->looked;
    case 16: return r->sifted;
    case 14: return r->part;
    case 10: return r->text.cap + r->marks_cap * sizeof *r->marks;
    default: return 0;
    }
}

uint32_t bql_column_number(uint64_t handle, uint32_t column, uint32_t what) {
    const Result *r = held(handle);
    if (column >= r->columns) return 0;
    return what == 0 ? r->type_ids[column] : what == 1 ? r->table_ids[column] : r->table_columns[column];
}

static int64_t give(const char *text, size_t n, uint8_t *out, size_t room) {
    size_t copied = n < room ? n : room;
    if (copied) memcpy(out, text, copied);
    return (int64_t)n;
}

// Copies as much as fits and returns the full length.
int64_t bql_text(uint64_t handle, uint32_t what, uint8_t *out, size_t room) {
    const Result *r = held(handle);
    const char *t = what == 0 ? r->error : what == 1 ? r->code : what == 2 ? r->hint : r->command;
    return t ? give(t, strlen(t), out, room) : 0;
}

int64_t bql_column_text(uint64_t handle, uint32_t column, uint32_t what, uint8_t *out, size_t room) {
    const Result *r = held(handle);
    if (column >= r->columns) return 0;
    const char *t = what == 0 ? r->names[column] : what == 1 ? r->types[column] : r->places[column];
    return t ? give(t, strlen(t), out, room) : 0;
}

const char *result_cell(const Result *r, uint64_t row, uint32_t column, size_t *len) {
    size_t at = (size_t)row * r->columns + column;
    const uint8_t *p = (const uint8_t *)r->text.data + r->marks[at / STEP];
    for (size_t skip = at % STEP;; skip--) {
        uint64_t size = 0;
        int shift = 0;
        for (;; shift += 7) {
            size |= (uint64_t)(*p & 127) << shift;
            if (*p++ < 128) break;
        }
        // Without a value the length says whether there is a null, or nothing at all.
        if (skip == 0) { *len = size ? (size_t)size - 1 : shift ? 1 : 0; return size ? (const char *)p : NULL; }
        if (size) p += size - 1;
    }
}

// Returns -1 for null, and -2 where a document of Convex has no such field.
int64_t bql_cell(uint64_t handle, uint64_t row, uint32_t column, uint8_t *out, size_t room) {
    const Result *r = held(handle);
    if (row >= r->rows || column >= r->columns) return -1;
    size_t len;
    const char *text = result_cell(r, row, column, &len);
    return text ? give(text, len, out, room) : len ? -2 : -1;
}
