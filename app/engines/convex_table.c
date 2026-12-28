// Live tables. SQLite asks here for the rows of a table, and they come from Convex. See `convex.h`.
#include "convex.h"

#include <math.h>
#include <openssl/evp.h>
#include <stdio.h>
#include <stdlib.h>

// A page is small at first, so that the first rows are there at once, and then as large as Convex gives.
enum { FIRST = 100, MOST = 8000, PER_ASK = 500, SEVERAL = 50 };
// How much of a table is kept while a statement asks for it again and again.
static const size_t HOLD = (size_t)256 << 20;

typedef struct { sqlite3_vtab base; Convex *c; Table *t; } Live;

// ---- comparing as SQL does

// A value the way SQLite sees it. Nothing comes before numbers, then texts, and then bytes.
typedef struct { uint8_t rank; bool exact; int64_t whole; double real; const char *text; size_t len; char *own; } Key;

static void key_free(Key *k) { free(k->own); k->own = NULL; }

static Key key_of(Json v, const Field *f) {
    Key k = { 0 };
    uint32_t kind = convex_kind(v);
    if (!kind || kind == IS_NULL) return k;
    // Only a text without anything special in it can be looked at where it stands.
    if (kind == IS_TEXT) {
        k.rank = 2;
        k.text = v.p + 1;
        k.len = (size_t)(v.end - v.p) - 2;
        if (memchr(k.text, '\\', k.len)) {
            Buf out = { 0 };
            json_plain(&out, k.text, k.len);
            k.text = k.own = out.data;
            k.len = out.len;
        }
        return k;
    }
    convex_scalar(v, kind, f, &k.rank, &k.exact, &k.whole, &k.real, &k.own, &k.len);
    k.text = k.own;
    return k;
}

static Key key_from(sqlite3_value *v, const Field *f) {
    Key k = { 0 };
    uint32_t kind = f->holds & ~(uint32_t)IS_NULL;
    bool one = kind && !(kind & (kind - 1));
    int type = one && (kind & (IS_WHOLE | IS_REAL | IS_YES)) ? sqlite3_value_numeric_type(v) : sqlite3_value_type(v);
    if (type == SQLITE_NULL) return k;
    if (one && kind == IS_YES && type == SQLITE_TEXT) {
        const char *word = (const char *)sqlite3_value_text(v);
        bool yes = !sqlite3_stricmp(word, "true");
        if (yes || !sqlite3_stricmp(word, "false")) { k.rank = 1; k.exact = true; k.whole = yes; k.real = yes; return k; }
    }
    if ((type == SQLITE_INTEGER || type == SQLITE_FLOAT) && !(one && kind == IS_TEXT)) {
        k.rank = 1;
        k.exact = type == SQLITE_INTEGER;
        k.whole = k.exact ? sqlite3_value_int64(v) : 0;
        k.real = sqlite3_value_double(v);
        return k;
    }
    k.rank = type == SQLITE_BLOB ? 3 : 2;
    const char *p = type == SQLITE_BLOB ? sqlite3_value_blob(v) : (const char *)sqlite3_value_text(v);
    k.len = (size_t)sqlite3_value_bytes(v);
    k.text = k.own = copy_bytes((const uint8_t *)(p ? p : ""), k.len);
    return k;
}

static int whole_against(int64_t a, double b) {
    if (b >= 9223372036854775808.0) return -1;
    if (b < -9223372036854775808.0) return 1;
    int64_t low = (int64_t)b;
    if (a != low) return a < low ? -1 : 1;
    double rest = b - (double)low;
    return rest > 0 ? -1 : rest < 0 ? 1 : 0;
}

static int compare(const Key *a, const Key *b) {
    if (a->rank != b->rank) return a->rank < b->rank ? -1 : 1;
    if (a->rank == 0) return 0;
    if (a->rank == 1) {
        if (a->exact && b->exact) return a->whole < b->whole ? -1 : a->whole > b->whole;
        if (a->exact) return whole_against(a->whole, b->real);
        if (b->exact) return -whole_against(b->whole, a->real);
        return a->real < b->real ? -1 : a->real > b->real;
    }
    int by = memcmp(a->text, b->text, a->len < b->len ? a->len : b->len);
    return by ? by : a->len < b->len ? -1 : a->len > b->len;
}

// ---- what is asked for

typedef struct { uint32_t field; int op; Key *keys; uint32_t count; bool sent; } Check;
typedef struct { uint32_t field; bool down; } Order;

// Where a page began and ended, so that the next one goes on there.
typedef struct { uint64_t offset; char *cursor; } Stop;
typedef struct Plan {
    // What was asked, and at which places reading can begin again.
    char *ask;
    Stop *stops;
    uint32_t count;
    // The last page, which the next one often begins inside of.
    Buf page;
    uint64_t offset, rows;
    bool done;
} Plan;

typedef struct { char *text; size_t len; Key *keys; } Row;

typedef struct Held {
    char **docs;
    uint32_t *lens;
    uint32_t count, room;
    size_t bytes;
    // Which documents have which value in one field.
    uint32_t field, *heads, *chain, slots;
    bool ready;
} Held;

typedef struct {
    sqlite3_vtab_cursor base;
    Check *checks;
    uint32_t check_count;
    Order *orders;
    uint32_t order_count;
    // The request, without the place in it, and that place.
    char *ask, *cursor;
    bool single, done, over;
    uint32_t size, most;
    uint64_t skip, limit;
    // The page that rows come from, and what is left of it.
    Buf page;
    Json left;
    uint64_t page_at, page_rows;
    bool remember;
    // Rows without anything in them, for a count, and how many of them there were so far.
    uint64_t blanks, passed;
    bool blank;
    // Rows that were put in order here.
    Row *rows;
    uint32_t row_count, row_at;
    const Held *held;
    uint32_t held_at;
    // The document at hand, and where its fields are once somebody asks.
    Json doc;
    Json *cells;
    bool split;
} Cursor;

static Convex *convex_of(Cursor *u) { return ((Live *)u->base.pVtab)->c; }
static Table *table_of(Cursor *u) { return ((Live *)u->base.pVtab)->t; }

// SQLite keeps a text only, and the rest of the reason waits for whoever ran the statement.
static int broken(sqlite3_vtab *v, Convex *c) {
    sqlite3_free(v->zErrMsg);
    v->zErrMsg = sqlite3_mprintf("%s", c->why && c->why->error ? c->why->error : "Convex did not answer.");
    return SQLITE_ERROR;
}

static Result *fresh_why(Convex *c) {
    if (c->why) result_drop(c->why);
    return c->why = result_new();
}

// ---- documents that are kept for a while

static void held_free(Held *h) {
    if (!h) return;
    for (uint32_t i = 0; i < h->count; i++) free(h->docs[i]);
    free(h->docs); free(h->lens); free(h->heads); free(h->chain);
    free(h);
}

static void held_add(Held *h, Json doc) {
    if (h->count == h->room) {
        h->room = h->room ? h->room * 2 : 64;
        h->docs = realloc(h->docs, h->room * sizeof *h->docs);
        h->lens = realloc(h->lens, h->room * sizeof *h->lens);
        if (!h->docs || !h->lens) abort();
    }
    size_t n = (size_t)(doc.end - doc.p);
    h->docs[h->count] = copy_bytes((const uint8_t *)doc.p, n);
    h->lens[h->count++] = (uint32_t)n;
    h->bytes += n;
}

void convex_hold(Table *t, Json doc) {
    if (!t->held) t->held = calloc(1, sizeof *t->held);
    if (!t->held) abort();
    t->held->ready = true;
    if (doc.p) held_add(t->held, doc);
}

static void plan_free(Plan *p) {
    if (!p) return;
    for (uint32_t i = 0; i < p->count; i++) free(p->stops[i].cursor);
    free(p->stops); free(p->page.data); free(p->ask);
    free(p);
}

void convex_table_drop(Table *t) {
    plan_free(t->plan);
    held_free(t->held);
    t->plan = NULL;
    t->held = NULL;
    t->asked = 0;
}

void convex_statement_over(Convex *c) {
    for (uint32_t i = 0; i < c->count; i++) { held_free(c->tables[i]->held); c->tables[i]->held = NULL; c->tables[i]->asked = 0; }
    held_free(c->olds);
    c->olds = NULL;
}

static uint32_t hash_of(const Key *k) {
    uint32_t h = 2166136261u;
    if (k->rank == 1) {
        // Equal numbers have to meet, however they are written.
        double d = k->exact ? (double)k->whole : k->real;
        if (d == 0) d = 0;
        for (size_t i = 0; i < sizeof d; i++) h = (h ^ ((unsigned char *)&d)[i]) * 16777619u;
        return h;
    }
    for (size_t i = 0; i < k->len; i++) h = (h ^ (unsigned char)k->text[i]) * 16777619u;
    return h;
}

// ---- the fields of the document at hand

static void split(Convex *c, const Table *t, Json doc, Json *cells) {
    memset(cells, 0, t->count * sizeof *cells);
    if (!json_into(&doc, '{')) return;
    // The fields come in the order of their names, as do ours, so both are gone through side by side.
    for (uint32_t at = 0; json_more(&doc, '}');) {
        Json key = json_next(&doc), value = json_next(&doc);
        if (!value.p) return;
        const char *name = key.p + 1;
        size_t n = (size_t)(key.end - key.p) - 2;
        uint32_t i = at;
        for (; i < t->count; i++) {
            const char *own = t->fields[t->sorted[i]].name;
            if (!strncmp(own, name, n) && !own[n]) break;
        }
        if (i == t->count) for (i = 0; i < at; i++) { const char *own = t->fields[t->sorted[i]].name; if (!strncmp(own, name, n) && !own[n]) break; }
        const Field *f = i < t->count ? &t->fields[t->sorted[i]] : NULL;
        if (!f || strncmp(f->name, name, n) || f->name[n]) { convex_news(c, t, name, n, convex_kind(value)); continue; }
        if (!t->checked && !(f->holds & convex_kind(value))) convex_news(c, t, name, n, convex_kind(value));
        cells[t->sorted[i]] = value;
        at = i + 1;
    }
}

static Json *cells_of(Cursor *u) {
    if (!u->split) {
        split(convex_of(u), table_of(u), u->doc, u->cells);
        u->split = true;
    }
    return u->cells;
}

static bool passes(Cursor *u) {
    Table *t = table_of(u);
    for (uint32_t i = 0; i < u->check_count; i++) {
        const Check *k = &u->checks[i];
        if (k->sent) continue;
        // Whether a field is there at all can be asked for as well.
        if (k->count == 1 && k->keys[0].rank == 2 && k->keys[0].len == strlen(convex_missing) && !memcmp(k->keys[0].text, convex_missing, k->keys[0].len) && (k->op == SQLITE_INDEX_CONSTRAINT_EQ || k->op == SQLITE_INDEX_CONSTRAINT_NE || k->op == SQLITE_INDEX_CONSTRAINT_IS)) {
            if ((cells_of(u)[k->field].p == NULL) != (k->op != SQLITE_INDEX_CONSTRAINT_NE)) return false;
            continue;
        }
        Key is = key_of(cells_of(u)[k->field], &t->fields[k->field]);
        bool good = false;
        if (k->op == SQLITE_INDEX_CONSTRAINT_ISNULL) good = is.rank == 0;
        else if (k->op == SQLITE_INDEX_CONSTRAINT_ISNOTNULL) good = is.rank != 0;
        else if (k->op == SQLITE_INDEX_CONSTRAINT_IS) good = compare(&is, &k->keys[0]) == 0;
        else for (uint32_t j = 0; j < k->count && !good && is.rank; j++) {
            if (!k->keys[j].rank) continue;
            int by = compare(&is, &k->keys[j]);
            good = k->op == SQLITE_INDEX_CONSTRAINT_EQ ? by == 0 : k->op == SQLITE_INDEX_CONSTRAINT_NE ? by != 0 : k->op == SQLITE_INDEX_CONSTRAINT_LT ? by < 0
                : k->op == SQLITE_INDEX_CONSTRAINT_LE ? by <= 0 : k->op == SQLITE_INDEX_CONSTRAINT_GT ? by > 0 : by >= 0;
        }
        key_free(&is);
        if (!good) return false;
    }
    return true;
}

// ---- pages from Convex

static uint64_t rows_in(Json page) {
    uint64_t n = 0;
    if (json_into(&page, '[')) for (; json_more(&page, ']'); n++) if (!json_next(&page).p) break;
    return n;
}

static bool fetch(Cursor *u) {
    static const char *const names[] = { "page", "isDone", "continueCursor" };
    Convex *c = convex_of(u);
    Table *t = table_of(u);
    Buf args = { 0 };
    Json value, f[3];
    buf_say(&args, u->ask);
    // Files and jobs come from another function, which knows no filters.
    convex_say(&args, "\"paginationOpts\":{\"numItems\":%u,\"cursor\":", u->size);
    convex_text(&args, u->cursor);
    buf_say(&args, "}}");
    buf_add(&args, "", 1);
    bool ok = convex_call(c, "query", t->files ? "_system/frontend/fileStorageV2:fileMetadata" : t->system ? "_system/cli/tableData" : "_system/frontend/paginatedTableDocuments", NULL, args.data, true, &u->page, &value, fresh_why(c));
    free(args.data);
    if (!ok) return false;
    if (!json_fields(&value, names, f, 3) || json_kind(f[0]) != '[') return service_fail(c->why, BQL_ERROR, "", "Convex did not send a page of documents.");
    // A filter that Convex does not take comes back as a row that tells why.
    Json first = f[0];
    json_into(&first, '[');
    if (json_more(&first, ']')) {
        Json one = json_next(&first), said = json_get(one, "error");
        if (said.p && !json_get(one, "_id").p) {
            char *why = json_string(said);
            service_fail(c->why, BQL_ERROR, "", why ? why : "Convex refused the filter.");
            free(why);
            return false;
        }
    }
    u->left = f[0];
    json_into(&u->left, '[');
    free(u->cursor);
    u->cursor = json_string(f[2]);
    u->done = json_kind(f[1]) != 'f' || !u->cursor;
    if (u->remember) {
        u->page_at += u->page_rows;
        u->page_rows = rows_in(f[0]);
        Plan *p = t->plan;
        if (p && !u->done && (!p->count || p->stops[p->count - 1].offset < u->page_at + u->page_rows)) {
            p->stops = realloc(p->stops, (p->count + 1) * sizeof *p->stops);
            if (!p->stops) abort();
            p->stops[p->count++] = (Stop){ u->page_at + u->page_rows, copy_text(u->cursor) };
        }
    }
    u->size = u->size * 4 < MOST ? u->size * 4 : MOST;
    return true;
}

// The next document from wherever they come. False with `over` at the end, and without it when something failed.
static bool next_doc(Cursor *u) {
    for (;;) {
        u->split = false;
        if (u->held) {
            if (u->held_at == UINT32_MAX || (!u->held->heads && u->held_at >= u->held->count)) { u->over = true; return false; }
            u->doc = (Json){ u->held->docs[u->held_at], u->held->docs[u->held_at] + u->held->lens[u->held_at] };
            u->held_at = u->held->heads ? u->held->chain[u->held_at] : u->held_at + 1;
        } else {
            if (!u->left.p || !json_more(&u->left, ']')) {
                u->left = (Json){ 0 };
                if (u->done) { u->over = true; return false; }
                if (!fetch(u)) return false;
                continue;
            }
            u->doc = json_next(&u->left);
            if (!table_of(u)->system) convex_of(u)->read++;
            if (json_kind(u->doc) != '{') { service_fail(fresh_why(convex_of(u)), BQL_LOST, "", "Convex sent an incomplete answer. Try again."); return false; }
        }
        if (!passes(u)) continue;
        // What a document has now decides how a new value is read where the schema leaves it open.
        Convex *c = convex_of(u);
        if (!c->reading && !table_of(u)->files) {
            if (!c->olds && !(c->olds = calloc(1, sizeof *c->olds))) abort();
            if (c->olds->bytes < HOLD / 4) held_add(c->olds, u->doc);
        }
        return true;
    }
}

Json convex_old(Convex *c, const char *id) {
    Held *h = c->olds;
    Json none = { 0 };
    size_t n = strlen(id);
    if (!h || !h->count) return none;
    if (!h->heads || h->room != h->slots) {
        free(h->heads); free(h->chain);
        h->slots = h->room;
        h->heads = malloc(h->slots * sizeof *h->heads);
        h->chain = malloc(h->slots * sizeof *h->chain);
        if (!h->heads || !h->chain) abort();
        memset(h->heads, 255, h->slots * sizeof *h->heads);
        h->field = 0;
    }
    // `field` is how many are in already, since more can come while others are changed.
    for (; h->field < h->count; h->field++) {
        Json one = json_get((Json){ h->docs[h->field], h->docs[h->field] + h->lens[h->field] }, "_id");
        Key k = { .rank = 2, .text = one.p ? one.p + 1 : "", .len = one.p ? (size_t)(one.end - one.p) - 2 : 0 };
        uint32_t slot = hash_of(&k) & (h->slots - 1);
        h->chain[h->field] = h->heads[slot];
        h->heads[slot] = h->field;
    }
    Key want = { .rank = 2, .text = id, .len = n };
    for (uint32_t i = h->heads[hash_of(&want) & (h->slots - 1)]; i != UINT32_MAX; i = h->chain[i]) {
        Json doc = { h->docs[i], h->docs[i] + h->lens[i] }, one = json_get(doc, "_id");
        if (one.p && (size_t)(one.end - one.p) == n + 2 && !memcmp(one.p + 1, id, n)) return doc;
    }
    return none;
}

// ---- what SQLite wants, and what of it Convex can do

// Whether documents come in the wanted order when they are read along this index, behind `fixed` fields that have one value.
static bool runs_along(const Order *orders, uint32_t order_count, const Table *t, char *const *fields, uint32_t count, uint32_t fixed, bool *down) {
    uint32_t at = fixed;
    for (uint32_t i = 0; i < order_count; i++) {
        const Field *f = &t->fields[orders[i].field];
        if (i && orders[i].down != *down) return false;
        *down = orders[i].down;
        bool still = false;
        for (uint32_t j = 0; j < fixed && !still; j++) still = !strcmp(fields[j], f->name);
        if (still) continue;
        // Behind its own fields every index has the time and then the id.
        const char *next = at < count ? fields[at] : at == count && !(count == 1 && !strcmp(fields[0], "_creationTime")) && !(count == 1 && !strcmp(fields[0], "_id")) ? "_creationTime" : "_id";
        if (strcmp(next, f->name) || !f->sure) return false;
        // Not there and null are one for SQL and two for Convex, so what follows would be out of order.
        if (f->optional && (f->holds & IS_NULL) && i + 1 < order_count) return false;
        if (!strcmp(f->name, "_id")) return true;
        at++;
    }
    return true;
}

// The index that finds the least, and among equals one that has the documents in order. `asked` has every field, with 1 for a
// single value and 2 for a part of all values.
typedef struct { const char *name; char *const *fields; uint32_t count, fixed; int score; bool sorted, down; } Way;

static Way best_way(const Table *t, const uint8_t *asked, const Order *orders, uint32_t order_count) {
    static char *const time_only[] = { "_creationTime" }, *const id_only[] = { "_id" };
    Way best = { .fields = time_only, .count = 1, .score = -1 };
    for (uint32_t i = 0; i < t->index_count + 2 && !t->system; i++) {
        const Index *x = i < t->index_count ? &t->indexes[i] : NULL;
        if (x && (x->kind != INDEX_PLAIN || x->staged || !x->count)) continue;
        Way one = { x ? x->name : i == t->index_count ? "by_creation_time" : "by_id", x ? x->fields : i == t->index_count ? time_only : id_only, x ? x->count : 1, 0, 0, false, false };
        for (; one.fixed < one.count; one.fixed++) {
            uint8_t how = 0;
            for (uint32_t j = 0; j < t->count; j++) if (asked[j] && !strcmp(t->fields[j].name, one.fields[one.fixed])) how |= asked[j];
            if (how & 1) { one.score += 4; continue; }
            if (how) one.score += 2;
            break;
        }
        one.sorted = order_count && runs_along(orders, order_count, t, one.fields, one.count, one.fixed, &one.down);
        one.score = one.score * 2 + one.sorted;
        if (one.score > best.score || (one.score == best.score && i == t->index_count && !one.score)) best = one;
    }
    return best;
}

// What a plan says about this step, in the words that SQLite has for its own tables.
static void say_way(Buf *out, const Table *t, const Way *w, const uint8_t *asked, const Field *searched) {
    if (searched) {
        for (uint32_t i = 0; i < t->index_count; i++) {
            const Index *x = &t->indexes[i];
            if (x->kind == INDEX_SEARCH && !x->staged && x->count && !strcmp(x->fields[0], searched->name)) { convex_say(out, "!USING SEARCH INDEX %s (%s MATCH ?)", x->name, searched->name); return; }
        }
        return;
    }
    if (w->score < 4) { if (w->sorted) convex_say(out, "USING INDEX %s", w->name); return; }
    convex_say(out, strcmp(w->name, "by_id") ? "!USING INDEX %s (" : "!USING PRIMARY KEY (", w->name);
    for (uint32_t i = 0; i < w->count && i <= w->fixed; i++) {
        uint8_t how = 0;
        for (uint32_t j = 0; j < t->count; j++) if (!strcmp(t->fields[j].name, w->fields[i])) how |= asked[j];
        if (how) convex_say(out, "%s%s%s", i ? " AND " : "", w->fields[i], i < w->fixed ? "=?" : " in a range");
    }
    buf_say(out, ")");
}

// Whether an index begins with the field, so that Convex finds a value of it without reading everything.
static bool leads(const Table *t, const Field *f) {
    if (!strcmp(f->name, "_id")) return true;
    for (uint32_t j = 0; j < t->index_count; j++) if (t->indexes[j].kind == INDEX_PLAIN && !t->indexes[j].staged && t->indexes[j].count && !strcmp(t->indexes[j].fields[0], f->name)) return true;
    return false;
}

static int live_best(sqlite3_vtab *v, sqlite3_index_info *info) {
    Live *l = (Live *)v;
    const Table *t = l->t;
    Buf how = { 0 };
    int args = 0, limit = -1, offset = -1;
    bool all = true, unique = false, searched = false;
    double rows = t->rows ? (double)t->rows : 1, cost = 50;
    // What is asked of every field, for the words of a plan.
    uint8_t *asked_of = calloc(t->count + 1u, 1);
    const Field *looked_in = NULL;
    if (!asked_of) abort();
    for (int i = 0; i < info->nConstraint; i++) {
        const struct sqlite3_index_constraint *k = &info->aConstraint[i];
        int op = k->op;
        if (op == SQLITE_INDEX_CONSTRAINT_LIMIT) { if (k->usable) limit = i; continue; }
        if (op == SQLITE_INDEX_CONSTRAINT_OFFSET) { if (k->usable) offset = i; continue; }
        if (!k->usable || k->iColumn < 0 || (uint32_t)k->iColumn >= t->count) { all = false; continue; }
        const Field *f = &t->fields[k->iColumn];
        sqlite3_value *asked = NULL;
        // Whether the field is there at all.
        if (op == SQLITE_INDEX_CONSTRAINT_MATCH && sqlite3_vtab_rhs_value(info, i, &asked) == SQLITE_OK && asked && sqlite3_value_type(asked) == SQLITE_INTEGER) {
            convex_say(&how, "u%d,%d ", k->iColumn, sqlite3_value_int(asked) != 0);
            asked_of[k->iColumn] |= sqlite3_value_int(asked) ? 2 : 1;
            info->aConstraintUsage[i].argvIndex = ++args;
            info->aConstraintUsage[i].omit = 1;
            rows /= 4;
            continue;
        }
        if (op == SQLITE_INDEX_CONSTRAINT_MATCH) {
            bool there = false;
            for (uint32_t j = 0; j < t->index_count && !there; j++) there = t->indexes[j].kind == INDEX_SEARCH && !t->indexes[j].staged && t->indexes[j].count && !strcmp(t->indexes[j].fields[0], f->name);
            if (!there) {
                free(how.data);
                free(asked_of);
                sqlite3_free(v->zErrMsg);
                v->zErrMsg = sqlite3_mprintf("There is no search index on \"%w\", so match cannot look in it. Use like instead.", f->as);
                return SQLITE_ERROR;
            }
            // Convex looks for one text at a time, and match() itself sees to every further one.
            if (searched) { all = false; continue; }
            searched = true;
            looked_in = f;
            rows = rows < 1000 ? rows : 1000;
        } else if (op == SQLITE_INDEX_CONSTRAINT_EQ || op == SQLITE_INDEX_CONSTRAINT_IS) {
            if (!strcmp(f->name, "_id")) rows = 1;
            else {
                bool led = leads(t, f);
                rows /= led ? 50 : 10;
                if (!led) cost += (double)t->rows / 20;
            }
        } else if (op == SQLITE_INDEX_CONSTRAINT_LT || op == SQLITE_INDEX_CONSTRAINT_LE || op == SQLITE_INDEX_CONSTRAINT_GT || op == SQLITE_INDEX_CONSTRAINT_GE || op == SQLITE_INDEX_CONSTRAINT_ISNULL) rows /= 4;
        else if (op != SQLITE_INDEX_CONSTRAINT_NE && op != SQLITE_INDEX_CONSTRAINT_ISNOTNULL) { all = false; continue; }
        // Texts are only compared by their bytes here.
        if (sqlite3_stricmp(sqlite3_vtab_collation(info, i), "BINARY")) { all = false; continue; }
        bool in = op == SQLITE_INDEX_CONSTRAINT_EQ && sqlite3_vtab_in(info, i, 1);
        // Several ids find several documents, and a change would stop at the first one if SQLite took them for one.
        if (!strcmp(f->name, "_id") && !in && (op == SQLITE_INDEX_CONSTRAINT_EQ || op == SQLITE_INDEX_CONSTRAINT_IS)) unique = true;
        if (in && !strcmp(f->name, "_id")) rows = 5;
        convex_say(&how, "c%d,%d,%d ", k->iColumn, op, in);
        if (op == SQLITE_INDEX_CONSTRAINT_EQ || op == SQLITE_INDEX_CONSTRAINT_IS) asked_of[k->iColumn] |= 1;
        else if (op != SQLITE_INDEX_CONSTRAINT_NE && op != SQLITE_INDEX_CONSTRAINT_MATCH) asked_of[k->iColumn] |= 2;
        info->aConstraintUsage[i].argvIndex = ++args;
        info->aConstraintUsage[i].omit = 1;
    }
    bool ordered = info->nOrderBy > 0;
    for (int i = 0; i < info->nOrderBy; i++) ordered = ordered && info->aOrderBy[i].iColumn >= 0 && (uint32_t)info->aOrderBy[i].iColumn < t->count;
    if (ordered) for (int i = 0; i < info->nOrderBy; i++) convex_say(&how, "s%d,%d ", info->aOrderBy[i].iColumn, info->aOrderBy[i].desc);
    info->orderByConsumed = ordered;
    if (limit >= 0 && all && (ordered || !info->nOrderBy)) {
        buf_say(&how, "l ");
        info->aConstraintUsage[limit].argvIndex = ++args;
        if (offset >= 0) { buf_say(&how, "o "); info->aConstraintUsage[offset].argvIndex = ++args; info->aConstraintUsage[offset].omit = 1; }
    }
    // SQLite says that the key is used even when it only counts, so whether it really is shows later.
    if (!(info->colUsed & ~(sqlite3_uint64)1) && !args && !ordered) buf_say(&how, "n ");
    buf_add(&how, "", 1);
    if (rows < 1) rows = 1;
    Order *orders = calloc((size_t)info->nOrderBy + 1, sizeof *orders);
    if (!orders) abort();
    for (int i = 0; ordered && i < info->nOrderBy; i++) orders[i] = (Order){ (uint32_t)info->aOrderBy[i].iColumn, info->aOrderBy[i].desc };
    Way way = best_way(t, asked_of, orders, ordered ? (uint32_t)info->nOrderBy : 0);
    Buf words = { 0 };
    say_way(&words, t, &way, asked_of, looked_in);
    buf_add(&words, "", 1);
    // The words are for people, and what follows the tab is for `live_filter`.
    info->idxStr = sqlite3_mprintf("%s\t%s", words.data, how.data);
    free(words.data);
    free(orders);
    free(asked_of);
    info->needToFreeIdxStr = 1;
    info->estimatedRows = (sqlite3_int64)rows;
    info->estimatedCost = cost + rows;
    if (unique) info->idxFlags = SQLITE_INDEX_SCAN_UNIQUE;
    free(how.data);
    return info->idxStr ? SQLITE_OK : SQLITE_NOMEM;
}

// A number never fits a text, however alike they look. Without a word, that is a question that quietly finds nothing.
static void say_misfit(Convex *c, const Field *f, int op, const Key *k) {
    const char *sign = op == SQLITE_INDEX_CONSTRAINT_EQ ? "=" : op == SQLITE_INDEX_CONSTRAINT_GT ? ">" : op == SQLITE_INDEX_CONSTRAINT_GE ? ">=" : op == SQLITE_INDEX_CONSTRAINT_LT ? "<" : op == SQLITE_INDEX_CONSTRAINT_LE ? "<=" : op == SQLITE_INDEX_CONSTRAINT_NE ? "<>" : NULL;
    uint32_t kind = f->holds & ~(uint32_t)IS_NULL;
    if (c->misfit || !sign || !(kind == IS_REAL || kind == IS_WHOLE) || k->rank != 2) return;
    char out[480];
    size_t len = k->len;
    if (len > 60) for (len = 60; len && ((unsigned char)k->text[len] & 0xc0) == 0x80;) len--;
    if (len >= 10 && k->text[4] == '-' && k->text[7] == '-') snprintf(out, sizeof out, "%.120s holds numbers, and '%.*s' is a text. For a date, write moment(%.120s) %s '%.*s'.", f->as, (int)len, k->text, f->as, sign, (int)len, k->text);
    else snprintf(out, sizeof out, "%.120s holds numbers, so it cannot be compared with the text '%.*s'.", f->as, (int)len, k->text);
    c->misfit = true;
    session_note(c->session, 'w', out);
}

static void add_check(Cursor *u, uint32_t field, int op, sqlite3_value *v, bool in) {
    u->checks = realloc(u->checks, (u->check_count + 1) * sizeof *u->checks);
    if (!u->checks) abort();
    Check *k = &u->checks[u->check_count++];
    const Field *f = &table_of(u)->fields[field];
    *k = (Check){ .field = field, .op = op };
    sqlite3_value *one = v;
    for (int rc = in ? sqlite3_vtab_in_first(v, &one) : SQLITE_OK; rc == SQLITE_OK && one; rc = in ? sqlite3_vtab_in_next(v, &one) : SQLITE_DONE) {
        k->keys = realloc(k->keys, (k->count + 1) * sizeof *k->keys);
        if (!k->keys) abort();
        k->keys[k->count] = key_from(one, f);
        say_misfit(convex_of(u), f, op, &k->keys[k->count++]);
    }
}

// How a comparison goes to Convex. An exact one needs no second look, and any other lets more through than it should.
typedef struct { Buf low, high; const char *low_op, *high_op; bool eq, exact; } Bound;

static void key_json(Buf *out, const Key *k, uint32_t kind) {
    if (k->rank == 2) json_text(out, k->text, k->len);
    else if (k->rank == 3) convex_bytes(out, (const unsigned char *)k->text, k->len);
    else if (kind == IS_YES) buf_say(out, k->whole ? "true" : "false");
    else if (kind == IS_WHOLE) convex_whole(out, k->whole);
    else convex_real(out, k->exact ? (double)k->whole : k->real);
}

static bool bound_of(Bound *b, const Check *k, const Field *f) {
    uint32_t kind = f->holds & ~(uint32_t)IS_NULL;
    int op = k->op;
    if (op == SQLITE_INDEX_CONSTRAINT_IS) op = k->keys[0].rank ? SQLITE_INDEX_CONSTRAINT_EQ : SQLITE_INDEX_CONSTRAINT_ISNULL;
    if (op == SQLITE_INDEX_CONSTRAINT_ISNULL) { buf_say(&b->high, "null"); b->high_op = "lte"; return b->exact = true; }
    if (op == SQLITE_INDEX_CONSTRAINT_ISNOTNULL) { buf_say(&b->low, "null"); b->low_op = "gt"; return b->exact = true; }
    if (k->count != 1 || !k->keys[0].rank || op == SQLITE_INDEX_CONSTRAINT_NE) return false;
    const Key *key = &k->keys[0];
    bool lower = op == SQLITE_INDEX_CONSTRAINT_GT || op == SQLITE_INDEX_CONSTRAINT_GE, upper = op == SQLITE_INDEX_CONSTRAINT_LT || op == SQLITE_INDEX_CONSTRAINT_LE;
    bool open = op == SQLITE_INDEX_CONSTRAINT_GT || op == SQLITE_INDEX_CONSTRAINT_LT;
    bool fits = f->sure && (key->rank == 2 ? kind == IS_TEXT : key->rank == 3 ? kind == IS_BYTES : kind == IS_REAL || (kind == IS_WHOLE && key->exact) || (kind == IS_YES && key->exact && (key->whole == 0 || key->whole == 1)));
    double real = key->exact ? (double)key->whole : key->real;
    if (fits && key->rank == 1 && kind == IS_REAL && key->exact && (key->whole > 9007199254740992 || key->whole < -9007199254740992)) fits = false;
    if (fits && !(key->rank == 1 && kind == IS_REAL && real == 0)) {
        b->exact = true;
        if (!lower && !upper) { b->eq = true; key_json(&b->low, key, kind); return true; }
        key_json(lower ? &b->low : &b->high, key, kind);
        // What is not there comes before everything, and SQL never finds it with a comparison.
        if (upper) { buf_say(&b->low, "null"); b->low_op = "gt"; b->high_op = open ? "lt" : "lte"; } else b->low_op = open ? "gt" : "gte";
        return true;
    }
    // Yes and no are 1 and 0 for SQL, and stand behind all numbers in Convex.
    if (key->rank == 1 && (!kind || kind == IS_YES)) return false;
    if (key->rank == 1) {
        // Every int64 comes before every other number there, so the range goes from one kind to the other.
        double down = floor(real);
        if (!upper) {
            if (key->exact) convex_whole(&b->low, key->whole);
            else if (down >= -9223372036854775808.0 && down < 9223372036854775808.0) convex_whole(&b->low, (int64_t)down);
            else buf_say(&b->low, "null");
        } else buf_say(&b->low, "null");
        b->low_op = "gte";
        if (upper) b->low_op = "gt";
        if (!lower) { convex_real(&b->high, real == 0 ? 0.0 : nextafter(real, INFINITY)); b->high_op = "lte"; }
        return true;
    }
    // A text is one everywhere, unless it could also be how something else is shown.
    bool plain = key->rank == 2 && key->len && !strchr("[{", *key->text) && !(key->len == 4 && !memcmp(key->text, "true", 4)) && !(key->len == 5 && !memcmp(key->text, "false", 5)) && !(key->len == 3 && !memcmp(key->text, "NaN", 3));
    if (plain && !lower && !upper) { b->eq = b->exact = true; key_json(&b->low, key, IS_TEXT); return true; }
    return false;
}

static void bound_free(Bound *b) { free(b->low.data); free(b->high.data); *b = (Bound){ 0 }; }

static void in_base64(Buf *out, const Buf *in) {
    buf_room(out, in->len / 3 * 4 + 8);
    out->len += (size_t)EVP_EncodeBlock((unsigned char *)out->data + out->len, (const unsigned char *)in->data, (int)in->len);
}

static void say_clause(Buf *out, bool *first, const char *field, const char *op, const Buf *value) {
    if (!*first) buf_say(out, ",");
    *first = false;
    buf_say(out, "{\"field\":");
    convex_text(out, field);
    convex_say(out, ",\"op\":\"%s\",\"value\":", op);
    buf_add(out, value->data, value->len);
    buf_say(out, "}");
}

// Writes the request for what the cursor looks for. True when the documents come in the wanted order.
static bool plan(Cursor *u) {
    Table *t = table_of(u);
    Bound *bounds = calloc(u->check_count + 1u, sizeof *bounds);
    bool *good = calloc(u->check_count + 1u, sizeof *good);
    if (!bounds || !good) abort();
    const Check *search = NULL;
    for (uint32_t i = 0; i < u->check_count; i++) {
        if (u->checks[i].op == SQLITE_INDEX_CONSTRAINT_MATCH) { search = &u->checks[i]; u->checks[i].sent = true; continue; }
        if (!t->system) good[i] = bound_of(&bounds[i], &u->checks[i], &t->fields[u->checks[i].field]);
    }
    uint8_t *asked = calloc(t->count + 1u, 1);
    if (!asked) abort();
    for (uint32_t j = 0; j < u->check_count; j++) if (good[j]) asked[u->checks[j].field] |= bounds[j].eq ? 1 : 2;
    Way way = { .score = -1 };
    if (!search) way = best_way(t, asked, u->orders, u->order_count);
    free(asked);
    const char *best = way.name;
    char *const *fields = way.fields;
    uint32_t count = way.count, best_fixed = way.fixed;
    int best_score = way.score;
    bool sorted = way.sorted, down = way.down;
    Buf said = { 0 };
    bool *used = calloc(u->check_count + 1u, sizeof *used);
    if (!used) abort();
    if (search) {
        const char *in = t->fields[search->field].name;
        const Index *x = NULL;
        for (uint32_t i = 0; i < t->index_count && !x; i++) if (t->indexes[i].kind == INDEX_SEARCH && !t->indexes[i].staged && t->indexes[i].count && !strcmp(t->indexes[i].fields[0], in)) x = &t->indexes[i];
        buf_say(&said, "{\"order\":\"asc\",\"index\":{\"name\":");
        convex_text(&said, x->name);
        buf_say(&said, ",\"search\":");
        if (search->count && search->keys[0].rank >= 2) json_text(&said, search->keys[0].text, search->keys[0].len); else buf_say(&said, "\"\"");
        buf_say(&said, ",\"clauses\":[");
        bool first = true;
        for (uint32_t j = 1; j < x->count; j++) for (uint32_t i = 0; i < u->check_count; i++) {
            if (!good[i] || !bounds[i].eq || used[i] || strcmp(t->fields[u->checks[i].field].name, x->fields[j])) continue;
            if (!first) buf_say(&said, ",");
            first = false;
            buf_say(&said, "{\"enabled\":true,\"field\":");
            convex_text(&said, x->fields[j]);
            buf_say(&said, ",\"value\":");
            buf_add(&said, bounds[i].low.data, bounds[i].low.len);
            buf_say(&said, "}");
            used[i] = true;
            break;
        }
        buf_say(&said, "]}");
    } else {
        convex_say(&said, "{\"order\":\"%s\"", down ? "desc" : "asc");
        if (best && (best_score > 0 || strcmp(best, "by_creation_time"))) {
            buf_say(&said, ",\"index\":{\"name\":");
            convex_text(&said, best);
            buf_say(&said, ",\"clauses\":[");
            for (uint32_t at = 0; at <= best_fixed && at < count; at++) {
                uint32_t low = UINT32_MAX, high = UINT32_MAX, eq = UINT32_MAX;
                for (uint32_t j = 0; j < u->check_count; j++) {
                    if (!good[j] || used[j] || strcmp(t->fields[u->checks[j].field].name, fields[at])) continue;
                    if (bounds[j].eq) { if (eq == UINT32_MAX) eq = j; }
                    // A comparison that only keeps out what is not there gives its place to a real one.
                    else if (bounds[j].high_op) { if (high == UINT32_MAX) high = j; }
                    else if (bounds[j].low_op && low == UINT32_MAX) low = j;
                }
                if (eq != UINT32_MAX) {
                    convex_say(&said, "%s{\"type\":\"indexEq\",\"enabled\":true,\"value\":", at ? "," : "");
                    buf_add(&said, bounds[eq].low.data, bounds[eq].low.len);
                    buf_say(&said, "}");
                    used[eq] = true;
                    continue;
                }
                if (low == UINT32_MAX && high == UINT32_MAX) break;
                const Bound *from = low != UINT32_MAX ? &bounds[low] : bounds[high].low_op ? &bounds[high] : NULL;
                convex_say(&said, "%s{\"type\":\"indexRange\",\"enabled\":true", at ? "," : "");
                if (from) { convex_say(&said, ",\"lowerOp\":\"%s\",\"lowerValue\":", from->low_op); buf_add(&said, from->low.data, from->low.len); }
                if (high != UINT32_MAX) { convex_say(&said, ",\"upperOp\":\"%s\",\"upperValue\":", bounds[high].high_op); buf_add(&said, bounds[high].high.data, bounds[high].high.len); }
                buf_say(&said, "}");
                if (low != UINT32_MAX) used[low] = true;
                if (high != UINT32_MAX) used[high] = true;
                break;
            }
            buf_say(&said, "]}");
        }
    }
    buf_say(&said, ",\"clauses\":[");
    bool first = true;
    for (uint32_t i = 0; i < u->check_count; i++) {
        if (!good[i]) continue;
        const char *name = t->fields[u->checks[i].field].name;
        if (!used[i] && !search && best_score <= 0 && !t->system) convex_of(u)->sifted = true;
        if (!used[i] && bounds[i].eq) say_clause(&said, &first, name, "eq", &bounds[i].low);
        else if (!used[i]) {
            if (bounds[i].low_op) say_clause(&said, &first, name, bounds[i].low_op, &bounds[i].low);
            if (bounds[i].high_op) say_clause(&said, &first, name, bounds[i].high_op, &bounds[i].high);
        }
        u->checks[i].sent = bounds[i].exact;
    }
    buf_say(&said, "]}");
    Buf ask = { 0 };
    if (t->system) {
        // Files and jobs know neither filters nor indexes.
        sorted = u->order_count && runs_along(u->orders, u->order_count, t, (char *const[]){ "_creationTime" }, 1, 0, &down);
        const char *way = sorted && down ? "desc" : "asc";
        if (t->files) {
            buf_say(&ask, "{\"componentId\":");
            convex_text(&ask, t->component);
            convex_say(&ask, ",\"filters\":{\"order\":\"%s\"},", way);
        } else convex_say(&ask, "{\"table\":\"%s\",\"order\":\"%s\",", t->name, way);
    } else {
        buf_say(&ask, "{\"table\":");
        convex_text(&ask, t->name);
        buf_say(&ask, ",\"componentId\":");
        convex_text(&ask, t->component);
        buf_say(&ask, ",\"filters\":\"");
        in_base64(&ask, &said);
        buf_say(&ask, "\",");
    }
    buf_add(&ask, "", 1);
    u->ask = ask.data;
    for (uint32_t i = 0; i < u->check_count; i++) bound_free(&bounds[i]);
    free(bounds); free(good); free(used); free(said.data);
    return sorted || !u->order_count;
}

// ---- a cursor

static void cursor_clear(Cursor *u) {
    // The next page often begins with the last row of this one.
    Plan *p = u->remember ? table_of(u)->plan : NULL;
    if (p && u->page_rows && u->page.len && !strcmp(p->ask, u->ask)) {
        Buf was = p->page;
        p->page = u->page;
        u->page = was;
        p->offset = u->page_at;
        p->rows = u->page_rows;
        p->done = u->done;
    }
    for (uint32_t i = 0; i < u->check_count; i++) { for (uint32_t j = 0; j < u->checks[i].count; j++) key_free(&u->checks[i].keys[j]); free(u->checks[i].keys); }
    for (uint32_t i = 0; i < u->row_count; i++) { for (uint32_t j = 0; j < u->order_count; j++) key_free(&u->rows[i].keys[j]); free(u->rows[i].keys); free(u->rows[i].text); }
    free(u->checks); free(u->orders); free(u->rows); free(u->ask); free(u->cursor);
    sqlite3_vtab_cursor base = u->base;
    Json *cells = u->cells;
    Buf page = u->page;
    page.len = 0;
    *u = (Cursor){ .base = base, .cells = cells, .page = page };
}

static int live_open(sqlite3_vtab *v, sqlite3_vtab_cursor **out) {
    Cursor *u = calloc(1, sizeof *u);
    if (!u) return SQLITE_NOMEM;
    u->cells = calloc(((Live *)v)->t->count + 1u, sizeof *u->cells);
    if (!u->cells) { free(u); return SQLITE_NOMEM; }
    *out = &u->base;
    return SQLITE_OK;
}

static int live_close(sqlite3_vtab_cursor *v) {
    Cursor *u = (Cursor *)v;
    cursor_clear(u);
    free(u->page.data);
    free(u->cells);
    free(u);
    return SQLITE_OK;
}

static int by_order(const void *a, const void *b, void *with) {
    const Row *x = a, *y = b;
    const Cursor *u = with;
    for (uint32_t i = 0; i < u->order_count; i++) {
        int by = compare(&x->keys[i], &y->keys[i]);
        if (by) return u->orders[i].down ? -by : by;
    }
    return 0;
}

static void row_free(Cursor *u, Row *row) {
    for (uint32_t j = 0; j < u->order_count; j++) key_free(&row->keys[j]);
    free(row->keys);
    free(row->text);
}

// Reads everything there is and puts it in order. Where only the first rows are wanted, no more than twice as many are kept.
static bool sort_all(Cursor *u) {
    const Table *t = table_of(u);
    uint64_t most = u->limit == UINT64_MAX ? UINT64_MAX : u->limit + u->skip;
    if (most > 1u << 30) most = UINT64_MAX;
    uint32_t room = 0;
    while (next_doc(u)) {
        if (u->row_count == room) {
            room = room ? room * 2 : 256;
            u->rows = realloc(u->rows, room * sizeof *u->rows);
            if (!u->rows) abort();
        }
        Row *row = &u->rows[u->row_count++];
        row->len = (size_t)(u->doc.end - u->doc.p);
        row->text = copy_bytes((const uint8_t *)u->doc.p, row->len);
        row->keys = calloc(u->order_count, sizeof *row->keys);
        if (!row->keys) abort();
        for (uint32_t i = 0; i < u->order_count; i++) {
            Json v = cells_of(u)[u->orders[i].field];
            // The key points into the copy, which stays.
            if (v.p) v = (Json){ row->text + (v.p - u->doc.p), row->text + (v.end - u->doc.p) };
            row->keys[i] = key_of(v, &t->fields[u->orders[i].field]);
        }
        if (most != UINT64_MAX && u->row_count >= most * 2 + 1000) {
            convex_sort(u->rows, u->row_count, sizeof *u->rows, by_order, u);
            while (u->row_count > most) row_free(u, &u->rows[--u->row_count]);
        }
    }
    if (!u->over) return false;
    convex_sort(u->rows, u->row_count, sizeof *u->rows, by_order, u);
    u->over = false;
    u->row_at = u->skip < u->row_count ? (uint32_t)u->skip : u->row_count;
    u->skip = 0;
    return true;
}

// Goes on from where an earlier page of the same request ended, as near to the wanted row as possible.
static void resume(Cursor *u) {
    Table *t = table_of(u);
    if (t->plan && strcmp(t->plan->ask, u->ask)) { plan_free(t->plan); t->plan = NULL; }
    // From the beginning everything is read anew, so that a person sees what changed.
    if (t->plan && !u->skip) { plan_free(t->plan); t->plan = NULL; }
    u->remember = true;
    if (!t->plan) {
        t->plan = calloc(1, sizeof *t->plan);
        if (!t->plan) abort();
        t->plan->ask = copy_text(u->ask);
        return;
    }
    Plan *p = t->plan;
    if (p->page.len && p->offset <= u->skip && u->skip < p->offset + p->rows) {
        // The page that was read last has it already.
        buf_add(&u->page, p->page.data, p->page.len);
        u->left = json_get((Json){ u->page.data, u->page.data + u->page.len }, "value");
        u->left = json_get(u->left, "page");
        json_into(&u->left, '[');
        u->page_at = p->offset;
        u->page_rows = p->rows;
        u->skip -= p->offset;
        u->done = p->done;
        for (uint32_t i = 0; i < p->count; i++) if (p->stops[i].offset == p->offset + p->rows) u->cursor = copy_text(p->stops[i].cursor);
        return;
    }
    const Stop *near = NULL;
    for (uint32_t i = 0; i < p->count; i++) if (p->stops[i].offset <= u->skip && (!near || p->stops[i].offset > near->offset)) near = &p->stops[i];
    if (!near) return;
    u->cursor = copy_text(near->cursor);
    u->page_at = near->offset;
    u->skip -= near->offset;
}

// Whether the whole table is worth keeping, because this statement keeps asking for parts of it.
static bool hold(Cursor *u) {
    Convex *c = convex_of(u);
    Table *t = table_of(u);
    if (t->held && !t->held->ready) return false;
    if (!t->held) {
        // One question takes about as long as reading some hundred documents. So asking goes on until it has cost
        // about as much as the whole table does, and neither a small nor a large one is read the slow way for long.
        // Without an index every question reads all of it anyway.
        bool found = false;
        for (uint32_t i = 0; i < u->check_count && !found; i++) found = u->checks[i].op == SQLITE_INDEX_CONSTRAINT_MATCH || leads(t, &t->fields[u->checks[i].field]);
        uint64_t enough = !found ? 1 : t->rows ? 1 + t->rows / PER_ASK : 4;
        if (++t->asked <= enough || t->rows > 200000) return false;
        Cursor all = { .base = { u->base.pVtab }, .cells = calloc(t->count + 1u, sizeof(Json)), .size = MOST, .limit = UINT64_MAX };
        if (!all.cells) abort();
        plan(&all);
        Held *h = calloc(1, sizeof *h);
        if (!h) abort();
        while (h->bytes < HOLD && next_doc(&all)) held_add(h, all.doc);
        h->ready = all.over;
        t->held = h;
        cursor_clear(&all);
        free(all.page.data);
        free(all.cells);
        // When it is too much, every part is asked for by itself, as before.
        if (!h->ready) return false;
    }
    Held *h = t->held;
    const Check *eq = NULL;
    for (uint32_t i = 0; i < u->check_count && !eq; i++) if (u->checks[i].op == SQLITE_INDEX_CONSTRAINT_EQ && u->checks[i].count == 1) eq = &u->checks[i];
    if (eq && h->heads && h->field != eq->field) { free(h->heads); free(h->chain); h->heads = h->chain = NULL; }
    if (eq && !h->heads && h->count) {
        for (h->slots = 64; h->slots < h->count * 2;) h->slots *= 2;
        h->heads = malloc(h->slots * sizeof *h->heads);
        h->chain = malloc(h->count * sizeof *h->chain);
        Json *cells = calloc(t->count + 1u, sizeof *cells);
        if (!h->heads || !h->chain || !cells) abort();
        memset(h->heads, 255, h->slots * sizeof *h->heads);
        h->field = eq->field;
        for (uint32_t i = h->count; i--;) {
            split(c, t, (Json){ h->docs[i], h->docs[i] + h->lens[i] }, cells);
            Key k = key_of(cells[eq->field], &t->fields[eq->field]);
            uint32_t slot = hash_of(&k) & (h->slots - 1);
            h->chain[i] = h->heads[slot];
            h->heads[slot] = i;
            key_free(&k);
        }
        free(cells);
    }
    if (!eq && h->heads) { free(h->heads); free(h->chain); h->heads = h->chain = NULL; }
    u->held = h;
    u->held_at = eq && h->heads ? h->heads[hash_of(&eq->keys[0]) & (h->slots - 1)] : 0;
    return true;
}

// Reads documents of a table until there are no more or `most` of them went by, and learns every field on the way.
static bool walk(Convex *c, Table *t, uint64_t most) {
    Live own = { .c = c, .t = t };
    Cursor all = { .base = { &own.base }, .cells = calloc(t->count + 1u, sizeof(Json)), .size = MOST, .limit = UINT64_MAX };
    if (!all.cells) abort();
    plan(&all);
    for (uint64_t k = 0; k < most && next_doc(&all); k++) cells_of(&all);
    bool ok = !own.base.zErrMsg && !(c->why && c->why->error);
    cursor_clear(&all);
    free(all.page.data);
    free(all.cells);
    sqlite3_free(own.base.zErrMsg);
    return ok;
}

bool convex_read_through(Convex *c, const char *table, Result *r) {
    Table *t = convex_table(c, table);
    if (!t || t->checked || t->system || !t->rows) return true;
    if (c->why) result_drop(c->why);
    c->why = NULL;
    c->grown = false;
    if (!walk(c, t, UINT64_MAX)) return service_fail(r, c->why && c->why->status ? c->why->status : BQL_ERROR, c->why && c->why->code ? c->why->code : "", c->why && c->why->error ? c->why->error : "The table could not be read to its end.");
    return !c->grown || convex_look(c, r);
}

bool convex_dig(Convex *c, const char *sql, bool whole) {
    c->grown = false;
    for (uint32_t i = 0; i < c->count; i++) {
        Table *t = c->tables[i];
        size_t n = strlen(t->as);
        bool named = false;
        for (const char *p = sql; *p && !named; p++) named = !sqlite3_strnicmp(p, t->as, (int)n);
        if (!named || t->checked || t->system) continue;
        walk(c, t, whole ? UINT64_MAX : MOST * 2);
    }
    return c->grown;
}

// Documents by their ids, all in one request.
// Files are asked for one by one, since only then their address comes along.
static bool files_by_ids(Cursor *u, const Check *k) {
    Convex *c = convex_of(u);
    Table *t = table_of(u);
    Buf found = { 0 };
    bool ok = true;
    buf_say(&found, "[");
    for (uint32_t from = 0, n; ok && from < k->count; from += n) {
        Asks asks = { 0 };
        Buf reply = { 0 };
        Json values[SEVERAL];
        uint32_t some = 0;
        for (n = 0; n < SEVERAL && from + n < k->count; n++) {
            const Key *id = &k->keys[from + n];
            Buf args = { 0 };
            if (id->rank != 2 || !id->len) continue;
            buf_say(&args, "{\"componentId\":");
            convex_text(&args, t->component);
            buf_say(&args, ",\"storageId\":");
            json_text(&args, id->text, id->len);
            buf_say(&args, "}");
            buf_add(&args, "", 1);
            convex_add(&asks, "_system/frontend/fileStorageV2:getFile", NULL, args.data);
            free(args.data);
            some++;
        }
        if (some) {
            Result *own = result_new();
            ok = convex_ask(c, &asks, "query", true, &reply, values, own);
            // An id that belongs to something else is no file, and that is no mistake.
            if (!ok && some == 1 && own->status != BQL_LOST && own->status != BQL_CANCELLED) { ok = true; values[0] = (Json){ 0 }; }
            if (!ok) service_fail(fresh_why(c), own->status, "", own->error ? own->error : "");
            result_drop(own);
        }
        for (uint32_t i = 0; ok && i < some; i++) if (json_kind(values[i]) == '{') { if (found.len > 1) buf_say(&found, ","); buf_add(&found, values[i].p, (size_t)(values[i].end - values[i].p)); }
        free(reply.data);
    }
    buf_say(&found, "]");
    free(u->page.data);
    u->done = true;
    u->page = found;
    u->left = (Json){ found.data, found.data + found.len };
    json_into(&u->left, '[');
    return ok;
}

static bool by_ids(Cursor *u, const Check *k) {
    if (table_of(u)->files) return files_by_ids(u, k);
    Convex *c = convex_of(u);
    Table *t = table_of(u);
    Buf args = { 0 };
    Json value;
    bool first = true;
    buf_say(&args, "{\"componentId\":");
    convex_text(&args, t->component);
    buf_say(&args, ",\"ids\":[");
    for (uint32_t i = 0; i < k->count; i++) {
        if (k->keys[i].rank != 2 || !k->keys[i].len) continue;
        buf_say(&args, first ? "{\"id\":" : ",{\"id\":");
        first = false;
        json_text(&args, k->keys[i].text, k->keys[i].len);
        buf_say(&args, ",\"tableName\":");
        convex_text(&args, t->name);
        buf_say(&args, "}");
    }
    buf_say(&args, "]}");
    buf_add(&args, "", 1);
    u->done = true;
    bool ok = first || convex_call(c, "query", "_system/frontend/listById", NULL, args.data, true, &u->page, &value, fresh_why(c));
    free(args.data);
    if (!ok || first) return ok;
    // An id without a document has a null in its place, so the ones that are there are put together.
    Buf found = { 0 };
    buf_say(&found, "[");
    if (json_into(&value, '[')) while (json_more(&value, ']')) {
        Json one = json_next(&value);
        if (json_kind(one) != '{') continue;
        if (found.len > 1) buf_say(&found, ",");
        buf_add(&found, one.p, (size_t)(one.end - one.p));
    }
    buf_say(&found, "]");
    free(u->page.data);
    u->page = found;
    u->left = (Json){ found.data, found.data + found.len };
    json_into(&u->left, '[');
    return true;
}

static int live_next(sqlite3_vtab_cursor *v) {
    Cursor *u = (Cursor *)v;
    u->split = false;
    if (u->blank) { u->passed++; u->over = !u->blanks || !--u->blanks; return SQLITE_OK; }
    if (u->rows) {
        if (u->row_at >= u->row_count) { u->over = true; return SQLITE_OK; }
        const Row *row = &u->rows[u->row_at++];
        u->doc = (Json){ row->text, row->text + row->len };
        return SQLITE_OK;
    }
    if (!next_doc(u)) return u->over ? SQLITE_OK : broken(v->pVtab, convex_of(u));
    return SQLITE_OK;
}

static int live_filter(sqlite3_vtab_cursor *v, int number, const char *how, int count, sqlite3_value **args) {
    Cursor *u = (Cursor *)v;
    Convex *c = convex_of(u);
    Table *t = table_of(u);
    cursor_clear(u);
    u->limit = UINT64_MAX;
    int at = 0;
    bool page = false;
    for (const char *p = strchr(how, '\t') + 1; *p; p = strchr(p, ' ') + 1) {
        int field, op, in;
        if (*p == 'c' && sscanf(p, "c%d,%d,%d", &field, &op, &in) == 3) add_check(u, (uint32_t)field, op, args[at++], in);
        else if (*p == 'u' && sscanf(p, "u%d,%d", &field, &op) == 2) {
            add_check(u, (uint32_t)field, op ? SQLITE_INDEX_CONSTRAINT_NE : SQLITE_INDEX_CONSTRAINT_IS, args[at++], false);
            Key *k = &u->checks[u->check_count - 1].keys[0];
            key_free(k);
            *k = (Key){ .rank = 2, .text = convex_missing, .len = strlen(convex_missing) };
        } else if (*p == 's' && sscanf(p, "s%d,%d", &field, &op) == 2) {
            u->orders = realloc(u->orders, (u->order_count + 1) * sizeof *u->orders);
            if (!u->orders) abort();
            u->orders[u->order_count++] = (Order){ (uint32_t)field, op };
        } else if (*p == 'l') { int64_t n = sqlite3_value_int64(args[at++]); if (n >= 0) u->limit = (uint64_t)n; page = true; }
        else if (*p == 'o') { int64_t n = sqlite3_value_int64(args[at++]); if (n > 0) u->skip = (uint64_t)n; }
        else if (*p == 'n') u->blank = true;
    }
    // Nothing is equal to a null, and nothing comes before or after one.
    for (uint32_t i = 0; i < u->check_count; i++) {
        const Check *k = &u->checks[i];
        bool any = k->op == SQLITE_INDEX_CONSTRAINT_ISNULL || k->op == SQLITE_INDEX_CONSTRAINT_ISNOTNULL || k->op == SQLITE_INDEX_CONSTRAINT_IS;
        for (uint32_t j = 0; j < k->count && !any; j++) any = k->keys[j].rank != 0;
        if (!any) { u->over = true; return SQLITE_OK; }
    }
    if (u->blank && (!t->system || t->files)) {
        Buf reply = { 0 }, ask = { 0 };
        Json value;
        if (!t->files) convex_say(&ask, "{\"tableName\":\"%s\",\"componentId\":", t->name); else buf_say(&ask, "{\"componentId\":");
        convex_text(&ask, t->component);
        buf_say(&ask, "}");
        buf_add(&ask, "", 1);
        bool ok = convex_call(c, "query", t->files ? "_system/frontend/fileStorageV2:numFiles" : "_system/frontend/tableSize", NULL, ask.data, true, &reply, &value, fresh_why(c));
        if (ok) t->rows = u->blanks = (uint64_t)strtod(value.p, NULL);
        free(reply.data);
        free(ask.data);
        u->over = !u->blanks;
        return ok ? SQLITE_OK : broken(v->pVtab, c);
    }
    u->blank = false;
    if (!u->limit) { u->over = true; return SQLITE_OK; }
    bool sorted = true;
    if (!hold(u)) {
        const Check *ids = NULL;
        for (uint32_t i = 0; i < u->check_count; i++) if (u->checks[i].op == SQLITE_INDEX_CONSTRAINT_EQ && !strcmp(t->fields[u->checks[i].field].name, "_id") && u->checks[i].count <= 1000) ids = &u->checks[i];
        if (ids) {
            if (!by_ids(u, ids)) return broken(v->pVtab, c);
            sorted = !u->order_count || ids->count == 1;
        } else {
            sorted = plan(u);
            bool exact = true;
            for (uint32_t i = 0; i < u->check_count; i++) exact = exact && u->checks[i].sent;
            // Only where Convex does all of it is the place of a row in its answer also the place in ours.
            if (page && sorted && exact) resume(u);
            uint64_t want = !page || !sorted ? FIRST : u->limit == UINT64_MAX ? FIRST : u->limit + u->skip;
            u->size = !sorted ? MOST : want < MOST ? (uint32_t)(want ? want : 1) : MOST;
        }
    } else sorted = !u->order_count;
    if (!sorted) return sort_all(u) ? live_next(v) : broken(v->pVtab, c);
    for (; u->skip; u->skip--) { if (!next_doc(u)) return u->over ? SQLITE_OK : broken(v->pVtab, c); }
    return live_next(v);
}

static int live_eof(sqlite3_vtab_cursor *v) { return ((Cursor *)v)->over; }

static int live_column(sqlite3_vtab_cursor *v, sqlite3_context *to, int i) {
    Cursor *u = (Cursor *)v;
    Table *t = table_of(u);
    // A column that a change leaves alone is not worked out.
    if (sqlite3_vtab_nochange(to) || (uint32_t)i >= t->count) return SQLITE_OK;
    if (u->blank) {
        // It was no count after all, so the documents are read, up to the one that SQLite is at.
        u->blank = false;
        plan(u);
        u->size = FIRST;
        for (uint64_t n = 0; n <= u->passed; n++) if (!next_doc(u)) {
            if (u->over) return SQLITE_OK;
            broken(v->pVtab, convex_of(u));
            sqlite3_result_error(to, v->pVtab->zErrMsg, -1);
            return SQLITE_ERROR;
        }
    }
    const Field *f = &t->fields[i];
    Json value = cells_of(u)[i];
    if (convex_of(u)->marks && (json_kind(value) == '[' || json_kind(value) == '{')) {
        Field bare = *f;
        bare.type = (Json){ 0 };
        convex_show(to, value, &bare);
    } else convex_show(to, value, f);
    return SQLITE_OK;
}

static int live_rowid(sqlite3_vtab_cursor *v, sqlite3_int64 *out) { *out = 0; return SQLITE_OK; }

// ---- a table

static int live_connect(sqlite3 *db, void *with, int count, const char *const *args, sqlite3_vtab **out, char **why) {
    Convex *c = with;
    Table *t = convex_table(c, args[2]);
    if (!t) { *why = sqlite3_mprintf("There is no table \"%w\" in this Convex deployment.", args[2]); return SQLITE_ERROR; }
    sqlite3_str *all = sqlite3_str_new(db);
    sqlite3_str_appendall(all, "CREATE TABLE x(");
    for (uint32_t i = 0; i < t->count; i++) {
        const Field *f = &t->fields[i];
        uint32_t kind = f->holds & ~(uint32_t)IS_NULL;
        // How SQL compares a column with something else follows from these.
        sqlite3_str_appendf(all, "%s\"%w\" %s%s", i ? ", " : "", f->as, kind == IS_TEXT ? "TEXT" : kind == IS_REAL ? "REAL" : kind == IS_WHOLE || kind == IS_YES ? "INTEGER" : "", i ? "" : " PRIMARY KEY NOT NULL");
    }
    sqlite3_str_appendall(all, ") WITHOUT ROWID");
    char *text = sqlite3_str_finish(all);
    int rc = text ? sqlite3_declare_vtab(db, text) : SQLITE_NOMEM;
    sqlite3_free(text);
    if (rc != SQLITE_OK) { *why = sqlite3_mprintf("%s", sqlite3_errmsg(db)); return rc; }
    Live *l = sqlite3_malloc(sizeof *l);
    if (!l) return SQLITE_NOMEM;
    *l = (Live){ .c = c, .t = t };
    *out = &l->base;
    return SQLITE_OK;
}

static int live_disconnect(sqlite3_vtab *v) { sqlite3_free(v); return SQLITE_OK; }

// A whole number that stays an int64 where a field could have plain numbers as well.
static void whole(sqlite3_context *to, int count, sqlite3_value **args) {
    (void)count;
    if (sqlite3_value_type(args[0]) == SQLITE_NULL) return;
    if (sqlite3_value_numeric_type(args[0]) != SQLITE_INTEGER) { sqlite3_result_error(to, "int64() takes a whole number of at most 64 bits.", -1); return; }
    sqlite3_result_int64(to, sqlite3_value_int64(args[0]));
    sqlite3_result_subtype(to, LITE_BIG);
}

// Milliseconds since 1970, which is how Convex keeps a time, as a date that every database reads. Parts of a millisecond stay.
static void moment(sqlite3_context *to, int count, sqlite3_value **args) {
    (void)count;
    int type = sqlite3_value_type(args[0]);
    if (type != SQLITE_INTEGER && type != SQLITE_FLOAT) { if (type != SQLITE_NULL) sqlite3_result_value(to, args[0]); return; }
    double ms = sqlite3_value_double(args[0]);
    // The years 1 to 9999. What lies outside is no time and stays what it was.
    if (!(ms >= -62135596800000.0 && ms < 253402300800000.0)) { sqlite3_result_value(to, args[0]); return; }
    int64_t micros = (int64_t)llround(ms * 1000), rest = micros % 1000000;
    if (rest < 0) rest += 1000000;
    time_t at = (time_t)((micros - rest) / 1000000);
    struct tm day;
    char out[64];
    gmtime_r(&at, &day);
    int n = snprintf(out, sizeof out, "%04d-%02d-%02d %02d:%02d:%02d", day.tm_year + 1900, day.tm_mon + 1, day.tm_mday, day.tm_hour, day.tm_min, day.tm_sec);
    if (rest) n += snprintf(out + n, sizeof out - (size_t)n, rest % 1000 ? ".%06d" : ".%03d", (int)(rest % 1000 ? rest : rest / 1000));
    snprintf(out + n, sizeof out - (size_t)n, "+00:00");
    sqlite3_result_text(to, out, -1, SQLITE_TRANSIENT);
}

static void unset(sqlite3_context *to, int count, sqlite3_value **args) { sqlite3_result_text(to, convex_missing, -1, SQLITE_STATIC); }

static int live_update(sqlite3_vtab *v, int count, sqlite3_value **args, sqlite3_int64 *id) {
    Live *l = (Live *)v;
    return convex_change(l->c, l->t, count, args, fresh_why(l->c)) ? SQLITE_OK : broken(v, l->c);
}
static int live_begin(sqlite3_vtab *v) { return SQLITE_OK; }
// Everything goes to Convex when SQLite is about to keep it, for all tables at once.
static int live_sync(sqlite3_vtab *v) {
    Convex *c = ((Live *)v)->c;
    return !c->change_count || convex_save(c, fresh_why(c)) ? SQLITE_OK : broken(v, c);
}
static int live_done(sqlite3_vtab *v) { convex_undo(((Live *)v)->c); return SQLITE_OK; }

static const sqlite3_module live = { .xConnect = live_connect, .xCreate = live_connect, .xBestIndex = live_best, .xDisconnect = live_disconnect, .xDestroy = live_disconnect, .xOpen = live_open,
    .xClose = live_close, .xFilter = live_filter, .xNext = live_next, .xEof = live_eof, .xColumn = live_column, .xRowid = live_rowid,
    .xUpdate = live_update, .xBegin = live_begin, .xSync = live_sync, .xCommit = live_done, .xRollback = live_done };

bool convex_live(Convex *c, Result *r) {
    bool ok = sqlite3_open(":memory:", &c->rows.here) == SQLITE_OK && sqlite3_create_module(c->rows.here, "convex", &live, c) == SQLITE_OK
        && sqlite3_create_function(c->rows.here, "unset", 0, SQLITE_UTF8 | SQLITE_DETERMINISTIC, NULL, unset, NULL, NULL) == SQLITE_OK
        && sqlite3_create_function(c->rows.here, "match", 2, SQLITE_UTF8 | SQLITE_DETERMINISTIC | SQLITE_SUBTYPE, NULL, convex_matches, NULL, NULL) == SQLITE_OK
        && sqlite3_create_function(c->rows.here, "int64", 1, SQLITE_UTF8 | SQLITE_DETERMINISTIC | SQLITE_RESULT_SUBTYPE, NULL, whole, NULL, NULL) == SQLITE_OK
        && sqlite3_create_function(c->rows.here, "moment", 1, SQLITE_UTF8 | SQLITE_DETERMINISTIC, NULL, moment, NULL, NULL) == SQLITE_OK
        && sqlite3_create_function(c->rows.here, "shown", 1, SQLITE_UTF8 | SQLITE_DETERMINISTIC | SQLITE_SUBTYPE, NULL, convex_shown, NULL, NULL) == SQLITE_OK;
    for (uint32_t i = 0; ok && i < c->count; i++) {
        char *made = sqlite3_mprintf("CREATE VIRTUAL TABLE \"%w\" USING convex()", c->tables[i]->as);
        ok = made && sqlite3_exec(c->rows.here, made, NULL, NULL, NULL) == SQLITE_OK;
        sqlite3_free(made);
    }
    return ok || service_fail(r, BQL_ERROR, "", sqlite3_errmsg(c->rows.here));
}
