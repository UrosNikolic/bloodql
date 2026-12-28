// Finds out which tables there are and what is in them. See `convex.h`.
#include "convex.h"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

// How many documents show what a table without a schema has, from its newest end and from its oldest.
enum { SAMPLE = 50, TOGETHER = 60, SIDES = 4, MANY = 40, LASTS = 60000 };

static void *more(void *old, uint32_t count, size_t each) {
    // Doubles whenever the number is a power of two.
    if (count & (count - 1)) return old;
    void *p = realloc(old, (count ? (size_t)count * 2 : 1) * each);
    if (!p) abort();
    memset((char *)p + (size_t)count * each, 0, (count ? (size_t)count : 1) * each);
    return p;
}

static void table_free(Table *t) {
    for (uint32_t i = 0; i < t->count; i++) { if (t->fields[i].as != t->fields[i].name) free(t->fields[i].as); free(t->fields[i].name); free(t->fields[i].to); free(t->fields[i].word); }
    for (uint32_t i = 0; i < t->index_count; i++) {
        for (uint32_t j = 0; j < t->indexes[i].count; j++) free(t->indexes[i].fields[j]);
        free(t->indexes[i].fields);
        free(t->indexes[i].name);
    }
    convex_table_drop(t);
    free(t->fields); free(t->sorted); free(t->indexes); free(t->name); free(t->as); free(t->component); free(t->path);
    free(t);
}

void convex_forget(Convex *c) {
    sqlite3_close_v2(c->rows.here);
    sqlite3_close_v2(c->shape.here);
    c->rows.here = c->shape.here = NULL;
    for (uint32_t i = 0; i < c->count; i++) table_free(c->tables[i]);
    for (uint32_t i = 0; i < c->text_count; i++) free(c->texts[i]);
    for (uint32_t i = 0; i < c->place_count; i++) { free(c->places[i].path); free(c->places[i].id); }
    convex_functions_free(c);
    c->told_functions = false;
    c->log_cursor = 0;
    free(c->tables);
    free(c->texts);
    free(c->places);
    c->places = NULL;
    c->place_count = 0;
    c->tables = NULL;
    c->texts = NULL;
    c->count = c->text_count = 0;
}

char *convex_keep(Convex *c, char *text) {
    c->texts = more(c->texts, c->text_count, sizeof *c->texts);
    return c->texts[c->text_count++] = text;
}

Table *convex_table(Convex *c, const char *as) {
    if (c->answer && !strcmp(c->answer->as, as)) return c->answer;
    for (uint32_t i = 0; i < c->count; i++) if (!sqlite3_stricmp(c->tables[i]->as, as)) return c->tables[i];
    return NULL;
}

static Table *named(Convex *c, const char *path, const char *name) {
    for (uint32_t i = 0; i < c->count; i++) if (!strcmp(c->tables[i]->name, name) && !strcmp(c->tables[i]->path, path)) return c->tables[i];
    return NULL;
}

Field *convex_field(const Table *t, const char *name, size_t len) {
    for (uint32_t i = 0; i < t->count; i++) if (strlen(t->fields[i].name) == len && !memcmp(t->fields[i].name, name, len)) return &t->fields[i];
    return NULL;
}

static Table *add_table(Convex *c, const char *component, const char *path, const char *name) {
    Table *t = named(c, path, name);
    if (t) return t;
    t = calloc(1, sizeof *t);
    if (!t) abort();
    t->name = copy_text(name);
    t->path = copy_text(path);
    t->component = component ? copy_text(component) : NULL;
    t->system = *name == '_';
    Buf as = { 0 };
    if (*path) convex_say(&as, "%s/", path);
    // SQLite keeps names like these for itself.
    if (!*path && !sqlite3_strnicmp(name, "sqlite_", 7)) buf_say(&as, "convex_");
    buf_say(&as, name);
    size_t base = as.len;
    buf_add(&as, "", 1);
    // `Users` and `users` are two tables in Convex and one in SQL.
    for (int n = 2; convex_table(c, as.data); n++) { as.len = base; convex_say(&as, "_%d", n); buf_add(&as, "", 1); }
    t->as = as.data;
    c->tables = more(c->tables, c->count, sizeof *c->tables);
    return c->tables[c->count++] = t;
}

static Field *add_field(Table *t, const char *name, size_t len) {
    Field *f = convex_field(t, name, len);
    if (f) return f;
    t->fields = more(t->fields, t->count, sizeof *t->fields);
    f = &t->fields[t->count++];
    f->name = copy_bytes((const uint8_t *)name, len);
    return f;
}

// ---- the schema

// A type for a field that several shapes of a document have.
static Json both(Convex *c, Json a, Json b) {
    if (!a.p || !b.p) return a.p ? a : b;
    size_t n = (size_t)(a.end - a.p), m = (size_t)(b.end - b.p);
    if (n == m && !memcmp(a.p, b.p, n)) return a;
    Buf out = { 0 };
    buf_say(&out, "{\"type\":\"union\",\"value\":[");
    buf_add(&out, a.p, n);
    buf_say(&out, ",");
    buf_add(&out, b.p, m);
    buf_say(&out, "]}");
    n = out.len;
    buf_add(&out, "", 1);
    char *text = convex_keep(c, out.data);
    return (Json){ text, text + n };
}

// The fields of an object, or of all objects that a document can be. False when it can be anything.
static bool take_shape(Convex *c, Table *t, Json type, bool first) {
    static const char *const names[] = { "type", "value" }, *const about[] = { "fieldType", "optional" };
    Json f[2], g[2];
    if (!json_fields(&type, names, f, 2)) return false;
    if (json_is(f[0], "union")) {
        bool known = json_into(&f[1], '[');
        for (; known && json_more(&f[1], ']'); first = false) known = take_shape(c, t, json_next(&f[1]), first);
        return known && !first;
    }
    if (!json_is(f[0], "object") || !json_into(&f[1], '{')) return false;
    uint32_t before = t->count;
    bool *here = calloc(before + 1u, 1);
    if (!here) abort();
    while (json_more(&f[1], '}')) {
        Json key = json_next(&f[1]), value = json_next(&f[1]);
        char *name = json_string(key);
        if (!name || !json_fields(&value, about, g, 2)) { free(name); break; }
        uint32_t had = t->count;
        Field *one = add_field(t, name, strlen(name));
        bool fresh = t->count > had;
        if (!fresh && one - t->fields < before) here[one - t->fields] = true;
        one->type = fresh ? g[0] : both(c, one->type, g[0]);
        one->optional |= json_kind(g[1]) == 't' || (fresh && !first);
        one->holds |= convex_holds(g[0]);
        free(name);
    }
    // What another shape has and this one has not can be missing.
    for (uint32_t i = 0; i < before; i++) if (!here[i] && *t->fields[i].name != '_') t->fields[i].optional = true;
    free(here);
    return true;
}

static void take_indexes(Table *t, Json list, int kind, bool staged) {
    static const char *const names[] = { "indexDescriptor", "fields", "searchField", "vectorField", "filterFields", "dimensions" };
    Json f[6];
    if (!json_into(&list, '[')) return;
    while (json_more(&list, ']')) {
        Json one = json_next(&list);
        if (!json_fields(&one, names, f, 6)) return;
        t->indexes = more(t->indexes, t->index_count, sizeof *t->indexes);
        Index *x = &t->indexes[t->index_count++];
        *x = (Index){ .name = json_string(f[0]), .kind = kind, .staged = staged };
        if (f[5].p) x->dimensions = (uint32_t)strtod(f[5].p, NULL);
        Json lead = kind == INDEX_SEARCH ? f[2] : f[3], rest = kind == INDEX_PLAIN ? f[1] : f[4];
        if (kind != INDEX_PLAIN && lead.p) { x->fields = more(x->fields, x->count, sizeof *x->fields); x->fields[x->count++] = json_string(lead); }
        if (json_into(&rest, '[')) while (json_more(&rest, ']')) {
            Json name = json_next(&rest);
            // Convex puts the time behind every index by itself.
            if (json_is(name, "_creationTime")) continue;
            x->fields = more(x->fields, x->count, sizeof *x->fields);
            x->fields[x->count++] = json_string(name);
        }
    }
}

static void take_schema(Convex *c, const char *component, const char *path, Json value) {
    static const char *const names[] = { "tables", "schemaValidation" };
    static const char *const about[] = { "tableName", "documentType", "indexes", "stagedDbIndexes", "searchIndexes", "stagedSearchIndexes", "vectorIndexes", "stagedVectorIndexes" };
    char *text = json_string(json_get(value, "active"));
    Json f[2], g[8];
    if (!text) return;
    convex_keep(c, text);
    Json all = { text, text + strlen(text) };
    if (!json_fields(&all, names, f, 2) || !json_into(&f[0], '[')) return;
    while (json_more(&f[0], ']')) {
        Json one = json_next(&f[0]);
        if (!json_fields(&one, about, g, 8)) return;
        char *name = json_string(g[0]);
        if (!name) return;
        Table *t = add_table(c, component, path, name);
        t->planned = true;
        t->shape = g[1];
        t->checked = take_shape(c, t, g[1], true) && json_kind(f[1]) != 'f';
        for (int i = 0; i < 6; i++) take_indexes(t, g[2 + i], i / 2, i % 2);
        free(name);
    }
}

// ---- what documents show

static void take_document(Table *t, Json doc, bool first, uint32_t *seen) {
    if (!json_into(&doc, '{')) return;
    while (json_more(&doc, '}')) {
        Json key = json_next(&doc), value = json_next(&doc);
        char *name = json_string(key);
        if (!name) return;
        uint32_t had = t->count;
        Field *f = add_field(t, name, strlen(name));
        if (t->count > had && !first) f->optional = true;
        f->holds |= convex_kind(value);
        if (f - t->fields < 1024) seen[f - t->fields]++;
        free(name);
    }
}

static void take_page(Table *t, Json value) {
    Json page = json_get(value, "page");
    t->all_seen = json_kind(json_get(value, "isDone")) == 't';
    uint32_t seen[1024] = { 0 }, all = 0;
    bool first = t->count <= 2;
    if (!json_into(&page, '[')) return;
    for (; json_more(&page, ']'); first = false, all++) take_document(t, json_next(&page), first, seen);
    for (uint32_t i = 0; i < t->count && i < 1024; i++) if (seen[i] < all && *t->fields[i].name != '_') t->fields[i].optional = true;
}

// What the documents of one deployment showed to any session is good for the next ones as well, since a field that few of
// them have takes a long look to find.
static struct { char *place; News news; } *shared;
static uint32_t shared_count;
static pthread_mutex_t sharing = PTHREAD_MUTEX_INITIALIZER;
enum { MOST_SHARED = 20000 };

static void place_of(const Convex *c, char *out, size_t room) { snprintf(out, room, "%s:%s", c->service.address.host, c->service.address.port); }

static void share(Convex *c, const char *table, const char *name, size_t len, uint32_t holds) {
    char place[600];
    place_of(c, place, sizeof place);
    pthread_mutex_lock(&sharing);
    uint32_t i = 0;
    while (i < shared_count && (strcmp(shared[i].news.table, table) || strncmp(shared[i].news.name, name, len) || shared[i].news.name[len] || strcmp(shared[i].place, place))) i++;
    if (i < shared_count) shared[i].news.holds |= holds;
    else if (i < MOST_SHARED) {
        shared = more(shared, shared_count, sizeof *shared);
        shared[shared_count].place = copy_text(place);
        shared[shared_count++].news = (News){ copy_text(table), copy_bytes((const uint8_t *)name, len), holds, false };
    }
    pthread_mutex_unlock(&sharing);
}

// When a session of this program last changed something in a deployment, so that the others look again.
static struct { char *place; int64_t at, data; } *touched;
static uint32_t touched_count;

void convex_touch(const Convex *c) {
    char place[600];
    place_of(c, place, sizeof place);
    pthread_mutex_lock(&sharing);
    uint32_t i = 0;
    while (i < touched_count && strcmp(touched[i].place, place)) i++;
    if (i == touched_count) {
        touched = more(touched, touched_count, sizeof *touched);
        touched[touched_count++].place = copy_text(place);
    }
    touched[i].at = convex_now();
    // Making or dropping a table leaves the documents of all others as they are.
    if (!c->naming) touched[i].data = touched[i].at;
    pthread_mutex_unlock(&sharing);
}

// When a session of this program last changed documents of the deployment.
static int64_t written_at(const Convex *c) {
    char place[600];
    int64_t at = 0;
    place_of(c, place, sizeof place);
    pthread_mutex_lock(&sharing);
    for (uint32_t i = 0; i < touched_count; i++) if (!strcmp(touched[i].place, place)) at = touched[i].data;
    pthread_mutex_unlock(&sharing);
    return at;
}

bool convex_stale(const Convex *c) {
    if (c->grown || convex_now() - c->looked > 2000) return true;
    char place[600];
    bool stale = false;
    place_of(c, place, sizeof place);
    pthread_mutex_lock(&sharing);
    for (uint32_t i = 0; i < touched_count; i++) if (!strcmp(touched[i].place, place)) stale = touched[i].at >= c->looked;
    pthread_mutex_unlock(&sharing);
    return stale;
}

void convex_unlearn(Convex *c, const char *table) {
    char place[600];
    place_of(c, place, sizeof place);
    uint32_t n = 0;
    for (uint32_t i = 0; i < c->news_count; i++) {
        if (strcmp(c->news[i].table, table)) { c->news[n++] = c->news[i]; continue; }
        free(c->news[i].table);
        free(c->news[i].name);
    }
    c->news_count = n;
    pthread_mutex_lock(&sharing);
    n = 0;
    for (uint32_t i = 0; i < shared_count; i++) {
        if (strcmp(shared[i].news.table, table) || strcmp(shared[i].place, place)) { shared[n++] = shared[i]; continue; }
        free(shared[i].place);
        free(shared[i].news.table);
        free(shared[i].news.name);
    }
    shared_count = n;
    pthread_mutex_unlock(&sharing);
}

void convex_news(Convex *c, const Table *t, const char *name, size_t len, uint32_t holds) {
    c->grown = true;
    if (holds) share(c, t->as, name, len, holds);
    for (uint32_t i = 0; i < c->news_count; i++) {
        News *n = &c->news[i];
        if (strcmp(n->table, t->as) || strncmp(n->name, name, len) || n->name[len]) continue;
        n->holds |= holds;
        return;
    }
    // Nobody looks at more columns than this.
    if (c->news_count >= 2000) return;
    c->news = more(c->news, c->news_count, sizeof *c->news);
    c->news[c->news_count++] = (News){ copy_text(t->as), copy_bytes((const uint8_t *)name, len), holds, false };
}

static void take_one(Convex *c, const News *n) {
    Table *t = convex_table(c, n->table);
    // Another table may have the name of one that was dropped, and nothing of an empty one is known.
    if (!t || t->checked || (!t->rows && !n->wished)) return;
    // A field that no document has anymore is over once all of them were seen.
    if (t->all_seen && !n->wished) return;
    uint32_t had = t->count;
    Field *f = add_field(t, n->name, strlen(n->name));
    f->holds |= n->holds;
    if (t->count > had) f->optional = true;
}

static void take_news(Convex *c) {
    char place[600];
    for (uint32_t i = 0; i < c->news_count; i++) take_one(c, &c->news[i]);
    place_of(c, place, sizeof place);
    pthread_mutex_lock(&sharing);
    for (uint32_t i = 0; i < shared_count; i++) if (!strcmp(shared[i].place, place)) take_one(c, &shared[i].news);
    pthread_mutex_unlock(&sharing);
}

#ifdef __APPLE__
typedef struct { Compare *order; void *who; } Turned;

static int turned(void *who, const void *a, const void *b) { const Turned *t = who; return t->order(a, b, t->who); }

void convex_sort(void *all, size_t count, size_t size, Compare *order, void *who) {
    if (count < 2) return;
    Turned t = { order, who };
    qsort_r(all, count, size, &t, turned);
}
#else
void convex_sort(void *all, size_t count, size_t size, Compare *order, void *who) { if (count > 1) qsort_r(all, count, size, order, who); }
#endif

static int by_name(const void *a, const void *b, void *with) {
    const Table *t = with;
    return strcmp(t->fields[*(const uint32_t *)a].name, t->fields[*(const uint32_t *)b].name);
}

// The own fields of Convex stand around the others, and every field gets a name that SQL can tell apart.
static void settle(Table *t, bool stored) {
    static const char *const own[] = { "_id", "_creationTime" };
    for (int i = 0; i < 2; i++) {
        // What a function gave back is no document, so it only has these when they came along.
        if (!stored && !convex_field(t, own[i], strlen(own[i]))) continue;
        Field *f = add_field(t, own[i], strlen(own[i]));
        Field one = *f;
        one.holds = i ? IS_REAL : IS_TEXT;
        one.optional = false;
        uint32_t at = (uint32_t)(f - t->fields);
        memmove(&t->fields[at], &t->fields[at + 1], (t->count - at - 1) * sizeof one);
        uint32_t to = i ? t->count - 1 : 0;
        memmove(&t->fields[to + 1], &t->fields[to], (t->count - 1 - to) * sizeof one);
        t->fields[to] = one;
    }
    t->sorted = malloc(t->count * sizeof *t->sorted);
    if (!t->sorted) abort();
    for (uint32_t i = 0; i < t->count; i++) {
        Field *f = &t->fields[i];
        t->sorted[i] = i;
        f->as = f->name;
        bool taken = !*f->name;
        for (uint32_t j = 0; j < i && !taken; j++) taken = !sqlite3_stricmp(t->fields[j].as, f->as);
        for (int n = 2; taken; n++) {
            Buf as = { 0 };
            convex_say(&as, "%s_%d", f->name, n);
            buf_add(&as, "", 1);
            if (f->as != f->name) free(f->as);
            f->as = as.data;
            taken = false;
            for (uint32_t j = 0; j < t->count && !taken; j++) taken = j != i && t->fields[j].as && !sqlite3_stricmp(t->fields[j].as, f->as);
        }
        if (f->type.p && !f->to) f->to = convex_link(f->type);
        uint32_t kind = f->holds & ~(uint32_t)IS_NULL;
        f->sure = (t->checked || *f->name == '_') && kind && !(kind & (kind - 1)) && kind < IS_LIST;
    }
    convex_sort(t->sorted, t->count, sizeof *t->sorted, by_name, t);
}

// ---- the tables in SQLite

// An id of one table or of one of several, and nothing else but null.
static bool only_ids(Json type) {
    static const char *const names[] = { "type", "value" };
    Json f[2];
    if (!json_fields(&type, names, f, 2)) return false;
    if (json_is(f[0], "id")) return true;
    if (!json_is(f[0], "union") || !json_into(&f[1], '[')) return false;
    bool some = false;
    while (json_more(&f[1], ']')) {
        Json one = json_next(&f[1]);
        if (json_is(json_get(one, "type"), "null")) continue;
        if (!only_ids(one)) return false;
        some = true;
    }
    return some;
}

// The name that Convex has for what a field holds, as TypeScript would write it.
static void type_name(Buf *out, const Field *f) {
    static const struct { uint32_t kind; const char *name; } all[] = { { IS_TEXT, "string" }, { IS_REAL, "number" }, { IS_WHOLE, "int64" }, { IS_YES, "boolean" }, { IS_BYTES, "bytes" }, { IS_LIST, "array" }, { IS_OBJECT, "object" } };
    uint32_t holds = f->holds & ~(uint32_t)IS_NULL;
    if (!strcmp(f->name, "_id") || (holds == IS_TEXT && (f->to || only_ids(f->type)))) { buf_say(out, "id"); return; }
    if (!f->holds || (f->holds & IS_ANY) == IS_ANY) { buf_say(out, "any"); return; }
    if (!holds) { buf_say(out, "null"); return; }
    bool first = true;
    for (size_t i = 0; i < sizeof all / sizeof *all; i++) {
        if (!(holds & all[i].kind)) continue;
        if (!first) buf_say(out, " | ");
        first = false;
        if (all[i].kind != IS_LIST || !f->type.p) { buf_say(out, all[i].name); continue; }
        Field of = { .name = "", .type = convex_inner(f->type, NULL, 0) };
        of.holds = of.type.p ? convex_holds(of.type) : 0;
        of.to = of.type.p ? convex_link(of.type) : NULL;
        // A list of a single kind is that kind with brackets.
        if (of.holds && !(of.holds & (of.holds - 1))) { type_name(out, &of); buf_say(out, "[]"); } else buf_say(out, "array");
        free(of.to);
    }
}

// The path of a field inside of others, such as `address.city`.
static void index_field(Buf *out, const Table *t, const char *path) {
    const char *dot = strchr(path, '.');
    const Field *f = convex_field(t, path, dot ? (size_t)(dot - path) : strlen(path));
    char *made = !f ? sqlite3_mprintf("'%q'", path) : dot ? sqlite3_mprintf("json_extract(\"%w\", '$.%q')", f->as, dot + 1) : sqlite3_mprintf("\"%w\"", f->as);
    if (!made) abort();
    buf_say(out, made);
    sqlite3_free(made);
}

void convex_sql(Buf *out, const char *how, ...) {
    va_list all;
    va_start(all, how);
    char *made = sqlite3_vmprintf(how, all);
    va_end(all);
    if (!made) abort();
    buf_say(out, made);
    sqlite3_free(made);
}

static void give_words(Table *t) {
    for (uint32_t i = 0; i < t->count; i++) {
        Buf type = { 0 };
        type_name(&type, &t->fields[i]);
        buf_add(&type, "", 1);
        t->fields[i].word = type.data;
    }
}

// Where an id stands inside a field, and how a join gets to it.
typedef struct { char label[200], before[160], after[160]; bool list, keys; } Spot;

static void add_link(Convex *c, const Table *t, const Field *f, const Spot *at, const char *to_name, Buf *out) {
    Table *to = named(c, t->path, to_name);
    if (!to) return;
    Buf joins = { 0 };
    if (at->list) {
        convex_sql(&joins, at->keys ? "{to} in (select key" : *at->after ? "{to} in (select value ->> '$%q'" : "{to} in (select value", at->after);
        convex_sql(&joins, *at->before ? " from json_each({from}, '$%q'))" : " from json_each({from}))", at->before);
    } else if (*at->before) convex_sql(&joins, "{to} = {from} ->> '$%q'", at->before);
    buf_add(&joins, "", 1);
    convex_sql(out, "INSERT OR IGNORE INTO _convex_links VALUES (%Q, %Q, %Q, %Q, %Q);\n", t->as, f->as, to->as, at->label, *joins.data ? joins.data : NULL);
    free(joins.data);
}

// Finds the ids in a field at any depth. A list within a list has no join that a person would want to read, so it stops there.
static void links_in(Convex *c, const Table *t, const Field *f, Json type, const Spot *at, int depth, Buf *out) {
    static const char *const names[] = { "type", "value", "values", "keys", "tableName" };
    Json v[5];
    if (depth > 8 || !json_fields(&type, names, v, 5)) return;
    if (json_is(v[0], "id")) {
        char *to = json_string(v[4]);
        if (to) add_link(c, t, f, at, to, out);
        free(to);
    } else if (json_is(v[0], "union") && json_into(&v[1], '[')) {
        while (json_more(&v[1], ']')) links_in(c, t, f, json_next(&v[1]), at, depth + 1, out);
    } else if ((json_is(v[0], "array") || json_is(v[0], "record")) && !at->list) {
        Spot in = *at;
        in.list = true;
        if (strlen(in.label) + 3 > sizeof in.label) return;
        strcat(in.label, "[]");
        links_in(c, t, f, json_is(v[0], "array") ? v[1] : json_get(v[2], "fieldType"), &in, depth + 1, out);
        in.keys = true;
        if (json_is(v[0], "record")) links_in(c, t, f, v[3], &in, depth + 1, out);
    } else if (json_is(v[0], "object") && !at->keys && json_into(&v[1], '{')) {
        while (json_more(&v[1], '}')) {
            char *name = json_string(json_next(&v[1]));
            Json about = json_next(&v[1]);
            Spot in = *at;
            char *path = in.list ? in.after : in.before;
            if (name && strlen(name) + 2 + strlen(path) <= sizeof in.before && strlen(name) + 2 + strlen(in.label) <= sizeof in.label) {
                strcat(strcat(path, "."), name);
                strcat(strcat(in.label, "."), name);
                links_in(c, t, f, json_get(about, "fieldType"), &in, depth + 1, out);
            }
            free(name);
        }
    }
}

static void describe(Convex *c, Table *t, Buf *out) {
    static const char *const kinds[] = { "database", "search", "vector" };
    convex_sql(out, "CREATE TABLE \"%w\" (", t->as);
    for (uint32_t i = 0; i < t->count; i++) {
        const Field *f = &t->fields[i];
        convex_sql(out, "%s\n    \"%w\" \"%w\"%s", i ? "," : "", f->as, f->word, i == 0 ? " PRIMARY KEY NOT NULL" : f->optional || (f->holds & IS_NULL) || !t->checked ? *f->name == '_' ? " NOT NULL" : "" : " NOT NULL");
        // A list of ids is no link that SQL knows.
        Table *to = f->to && (f->holds & IS_TEXT) ? named(c, t->path, f->to) : NULL;
        if (to) convex_sql(out, " REFERENCES \"%w\"(\"_id\")", to->as);
    }
    buf_say(out, "\n) WITHOUT ROWID;\n");
    for (uint32_t i = 0; i < t->index_count; i++) {
        const Index *x = &t->indexes[i];
        Buf names = { 0 };
        for (uint32_t j = 0; j < x->count; j++) { if (j) buf_say(&names, ", "); buf_say(&names, x->fields[j]); }
        buf_add(&names, "", 1);
        convex_sql(out, "INSERT INTO _convex_indexes VALUES (%Q, %Q, %Q, %Q, %d, %d);\n", t->as, x->name, kinds[x->kind], names.data, x->staged, (int)x->dimensions);
        free(names.data);
        if (x->kind != INDEX_PLAIN || x->staged || !x->count) continue;
        // Convex has names for indexes in every table, and SQLite only once.
        convex_sql(out, "CREATE INDEX \"%w.%w\" ON \"%w\" (", t->as, x->name, t->as);
        for (uint32_t j = 0; j < x->count; j++) { if (j) buf_say(out, ", "); index_field(out, t, x->fields[j]); }
        buf_say(out, ");\n");
    }
    for (uint32_t i = 0; i < t->count; i++) {
        const Field *f = &t->fields[i];
        Buf type = { 0 };
        if (f->type.p) convex_type_text(&type, f->type, 0);
        buf_add(&type, "", 1);
        Table *to = f->to ? named(c, t->path, f->to) : NULL;
        convex_sql(out, "INSERT INTO _convex_fields VALUES (%Q, %Q, %Q, %d, %Q, %Q, %Q, %d, %d);\n", t->as, f->as, f->name, f->optional, f->type.p ? type.data : NULL, to ? to->as : NULL, f->word,
            *f->name != '_' && (f->optional || (f->holds & IS_NULL) || !t->checked), *f->name != '_' && ((f->holds & IS_NULL) || !t->checked));
        free(type.data);
        Spot at = { 0 };
        if (f->type.p && strlen(f->as) < sizeof at.label) { strcpy(at.label, f->as); links_in(c, t, f, f->type, &at, 0, out); }
    }
    Buf script = { 0 };
    convex_script(&script, t);
    buf_add(&script, "", 1);
    // How many scheduled functions there are is not told without reading them.
    convex_sql(out, t->files ? "INSERT INTO _convex_tables VALUES (%Q, %Q, %Q, %d, %d, %lld, 1, NULL, NULL);\n" : t->system ? "INSERT INTO _convex_tables VALUES (%Q, %Q, %Q, 0, 0, NULL, 1, NULL, NULL);\n" : "INSERT INTO _convex_tables VALUES (%Q, %Q, %Q, %d, %d, %lld, 0, %Q, nullif(%d, 0));\n", t->as, t->path, t->name, t->planned, t->checked, (long long)t->rows, script.data, t->number);
    free(script.data);
    if (t->system && t->number) convex_sql(out, "UPDATE _convex_tables SET number = %u WHERE name = %Q;\n", t->number, t->as);
}

static bool build(Convex *c, Result *r) {
    Buf all = { 0 };
    // The lists stand beside the tables, so nobody who asks what there is takes them for some. They never go to a file.
    buf_say(&all, "PRAGMA temp_store = MEMORY;CREATE TEMP TABLE _convex_tables (name, component, own, planned, checked, documents, system, script, number);\nCREATE TEMP TABLE _convex_indexes (tbl, name, kind, fields, staged, dimensions);\nCREATE TEMP VIEW _convex_every_field AS SELECT rowid AS place, * FROM _convex_fields;\nCREATE TEMP TABLE _convex_fields (tbl, name, own, optional, type, links, word, empty, nulls);\nCREATE TEMP TABLE _convex_links (tbl, name, points, label, joins, UNIQUE (tbl, name, points, label));\nBEGIN;\n");
    for (uint32_t i = 0; i < c->count; i++) describe(c, c->tables[i], &all);
    buf_say(&all, "COMMIT;");
    buf_add(&all, "", 1);
    bool ok = sqlite3_open(":memory:", &c->shape.here) == SQLITE_OK && sqlite3_exec(c->shape.here, all.data, NULL, NULL, NULL) == SQLITE_OK;
    free(all.data);
    if (!ok) return service_fail(r, BQL_ERROR, "", sqlite3_errmsg(c->shape.here));
    return convex_live(c, r);
}

// ---- what a function gave back

void convex_answered(Convex *c) {
    if (!c->answer) return;
    if (c->rows.here) sqlite3_exec(c->rows.here, "DROP TABLE IF EXISTS temp.\"the answer\"", NULL, NULL, NULL);
    table_free(c->answer);
    c->answer = NULL;
}

static bool all_objects(Json list) {
    bool some = false;
    if (!json_into(&list, '[')) return false;
    for (; json_more(&list, ']'); some = true) if (convex_kind(json_next(&list)) != IS_OBJECT) return false;
    return some;
}

static void take_answer(Table *t, Json doc, bool bare) {
    uint32_t seen[1024] = { 0 };
    Buf made = { 0 };
    if (bare) {
        buf_say(&made, "{\"value\":");
        if (doc.p) buf_add(&made, doc.p, (size_t)(doc.end - doc.p)); else buf_say(&made, "null");
        buf_say(&made, "}");
        doc = (Json){ made.data, made.data + made.len };
    }
    take_document(t, doc, true, seen);
    convex_hold(t, doc);
    t->rows++;
    free(made.data);
}

bool convex_answer(Convex *c, Json value, Json type, Result *r) {
    convex_answered(c);
    Table *t = calloc(1, sizeof *t);
    if (!t) abort();
    c->answer = t;
    t->name = copy_text("the answer");
    t->as = copy_text("the answer");
    t->path = copy_text("");
    t->system = true;
    // A page of a query stands for its rows.
    Json page = convex_kind(value) == IS_OBJECT ? json_get(value, "page") : (Json){ 0 };
    if (json_kind(page) == '[' && json_get(value, "isDone").p) { value = page; type = type.p ? convex_inner(type, "page", 4) : type; }
    Json of = type.p && json_kind(value) == '[' ? convex_inner(type, NULL, 0) : (Json){ 0 };
    bool list = json_kind(value) == '[', rows = all_objects(value);
    if (list) {
        Json at = value;
        if (rows && of.p) take_shape(c, t, of, true);
        for (json_into(&at, '['); json_more(&at, ']');) take_answer(t, json_next(&at), !rows);
        if (!t->rows) add_field(t, "value", 5);
    } else {
        bool one = convex_kind(value) == IS_OBJECT && value.end - value.p > 2;
        if (one && type.p) take_shape(c, t, type, true);
        take_answer(t, value, !one);
    }
    // Without any rows there is still something to read.
    convex_hold(t, (Json){ 0 });
    settle(t, false);
    give_words(t);
    return sqlite3_exec(c->rows.here, "CREATE VIRTUAL TABLE temp.\"the answer\" USING convex()", NULL, NULL, NULL) == SQLITE_OK || service_fail(r, BQL_ERROR, "", sqlite3_errmsg(c->rows.here));
}

// ---- asking for all of it

int64_t convex_now(void) {
    struct timespec t;
#ifdef CLOCK_BOOTTIME
    clock_gettime(CLOCK_BOOTTIME, &t);
#else
    clock_gettime(CLOCK_MONOTONIC, &t);
#endif
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void args_of(Buf *out, const char *component) {
    out->len = 0;
    buf_say(out, "{\"componentId\":");
    convex_text(out, component);
    buf_say(out, "}");
    buf_add(out, "", 1);
}

// Files and scheduled functions have the same fields in every deployment, and no schema that would say so.
static Table *add_system(Convex *c, const char *component, const char *path, const char *name) {
    static const struct { const char *name; uint32_t holds; bool optional; } files[] = { { "contentType", IS_TEXT, true }, { "sha256", IS_TEXT, false }, { "size", IS_REAL, false }, { "url", IS_TEXT, true } },
        jobs[] = { { "name", IS_TEXT, false }, { "args", IS_LIST, false }, { "scheduledTime", IS_REAL, false }, { "completedTime", IS_REAL, true }, { "state", IS_OBJECT, false } };
    Table *t = add_table(c, component, path, name);
    t->files = !strcmp(name, "_storage");
    for (size_t i = 0; i < (t->files ? sizeof files / sizeof *files : sizeof jobs / sizeof *jobs); i++) {
        Field *f = add_field(t, t->files ? files[i].name : jobs[i].name, strlen(t->files ? files[i].name : jobs[i].name));
        f->holds |= t->files ? files[i].holds : jobs[i].holds;
        f->optional = t->files ? files[i].optional : jobs[i].optional;
    }
    return t;
}

// The server has other names for the tables it keeps itself, and only the number in front of an id is the same.
static uint32_t system_number(Json mapping, const char *name) {
    const char *own = !strcmp(name, "_storage") ? "_file_storage" : "_scheduled_jobs";
    uint32_t found = 0;
    if (json_into(&mapping, '{')) while (json_more(&mapping, '}')) {
        char *number = json_string(json_next(&mapping));
        if (json_is(json_next(&mapping), own) && number) found = (uint32_t)strtoul(number, NULL, 10);
        free(number);
    }
    return found;
}

static void take_names(Convex *c, const char *component, const char *path, Json mapping) {
    Json all = mapping;
    if (!json_into(&mapping, '{')) return;
    while (json_more(&mapping, '}')) {
        char *number = json_string(json_next(&mapping)), *name = json_string(json_next(&mapping));
        // These have another name for everybody but the server.
        if (name && *name != '_') add_table(c, component, path, name)->number = number ? (uint32_t)strtoul(number, NULL, 10) : 0;
        free(number);
        free(name);
    }
    if (!component) for (int i = 0; i < 2; i++) { const char *name = i ? "_scheduled_functions" : "_storage"; add_system(c, component, path, name)->number = system_number(all, name); }
}

static void take_more_names(Convex *c, Json value) {
    Json page = json_get(value, "page");
    if (json_into(&page, '[')) while (json_more(&page, ']')) {
        char *name = json_string(json_get(json_next(&page), "name"));
        if (name && *name != '_') add_table(c, NULL, "", name);
        free(name);
    }
}

// One question about a table: how many documents it has, or some of them from one of its ends.
typedef struct { Table *t; bool page, second, silent; } Wanted;
typedef struct { Convex *line; const Wanted *all; uint32_t count; Json values[TOGETHER]; Buf reply; Result *r; bool ok; } Part;

static void *ask_part(void *arg) {
    static const char *const ends[] = { "eyJjbGF1c2VzIjpbXSwib3JkZXIiOiJkZXNjIn0=", "eyJjbGF1c2VzIjpbXSwib3JkZXIiOiJhc2MifQ==" };
    Part *p = arg;
    Asks asks = { 0 };
    Buf args = { 0 };
    for (uint32_t i = 0; i < p->count; i++) {
        const Wanted *w = &p->all[i];
        args.len = 0;
        convex_say(&args, w->page ? "{\"table\":\"%s\",\"componentId\":" : "{\"tableName\":\"%s\",\"componentId\":", w->t->name);
        convex_text(&args, w->t->component);
        if (w->page) convex_say(&args, ",\"filters\":\"%s\",\"paginationOpts\":{\"numItems\":%d,\"cursor\":null}", ends[w->second], SAMPLE);
        buf_say(&args, "}");
        buf_add(&args, "", 1);
        convex_add(&asks, w->page ? "_system/frontend/paginatedTableDocuments" : "_system/frontend/tableSize", NULL, args.data);
    }
    p->ok = convex_ask(p->line, &asks, "query", true, &p->reply, p->values, p->r);
    free(args.data);
    return NULL;
}

// Asks all of it, over several connections when there is much, and takes the answers in the order of the questions.
static bool ask_all(Convex *c, Wanted *all, uint32_t count, Result *r) {
    Convex *lines = count > TOGETHER ? calloc(SIDES, sizeof *lines) : NULL;
    if (count > TOGETHER && !lines) abort();
    bool ok = true;
    for (uint32_t from = 0; ok && from < count;) {
        Part parts[SIDES] = { 0 };
        pthread_t threads[SIDES];
        bool runs[SIDES] = { 0 };
        uint32_t sides = 0;
        for (; sides < SIDES && from < count; sides++) {
            Part *p = &parts[sides];
            *p = (Part){ .line = c, .all = &all[from], .count = count - from < TOGETHER ? count - from : TOGETHER, .r = sides ? result_new() : r };
            if (sides) { convex_line(c, &lines[sides]); p->line = &lines[sides]; }
            from += p->count;
        }
        for (uint32_t i = 1; i < sides; i++) runs[i] = !pthread_create(&threads[i], NULL, ask_part, &parts[i]);
        ask_part(&parts[0]);
        for (uint32_t i = 1; i < sides; i++) if (runs[i]) pthread_join(threads[i], NULL); else ask_part(&parts[i]);
        for (uint32_t i = 0; i < sides; i++) {
            Part *p = &parts[i];
            if (ok && !p->ok) { ok = false; if (i) service_fail(r, p->r->status, p->r->code ? p->r->code : "", p->r->error ? p->r->error : "Convex did not answer."); }
            for (uint32_t k = 0; ok && k < p->count; k++) {
                Wanted *w = &all[(size_t)(p->all - all) + k];
                if (w->page) take_page(w->t, p->values[k]);
                else if (p->values[k].p) w->t->rows = (uint64_t)strtod(p->values[k].p, NULL);
                else w->silent = true;
            }
            free(p->reply.data);
            if (i) result_drop(p->r);
        }
    }
    for (uint32_t i = 1; lines && i < SIDES; i++) if (lines[i].session) service_disconnect(c->session, &lines[i].service);
    free(lines);
    return ok;
}

// What the documents of a table showed a moment ago, when it is still the same table and nobody here wrote anything since.
static bool take_known(Table *t, Convex *was, int64_t written) {
    const Table *o = convex_table(was, t->as);
    if (!o || !o->sampled || o->sampled <= written || convex_now() - o->sampled > LASTS || o->number != t->number || o->checked) return false;
    for (uint32_t i = 0; i < o->count; i++) {
        Field *f = add_field(t, o->fields[i].name, strlen(o->fields[i].name));
        f->holds |= o->fields[i].holds;
        f->optional = f->optional || o->fields[i].optional;
    }
    t->sampled = o->sampled;
    return true;
}

// The size of every table, and some documents of those that no schema describes.
static bool sample(Convex *c, Convex *was, Result *r) {
    Wanted *all = NULL;
    uint32_t count = 0, loose = 0, sizes;
    int64_t written = written_at(c), now = convex_now();
    for (uint32_t i = 0; i < c->count; i++) loose += !c->tables[i]->system && !c->tables[i]->checked;
    bool many = loose > MANY;
    for (uint32_t i = 0; i < c->count; i++) for (int k = 0; k < (c->tables[i]->system ? 0 : c->tables[i]->checked || many ? 1 : 3); k++) {
        all = more(all, count, sizeof *all);
        all[count++] = (Wanted){ .t = c->tables[i], .page = k > 0, .second = k > 1 };
    }
    bool ok = ask_all(c, all, count, r);
    // In a project with hundreds of tables most are empty or were just looked at, so only the others are asked for documents.
    sizes = count;
    count = 0;
    for (uint32_t i = 0; ok && many && i < sizes; i++) {
        Wanted one = all[i];
        if (one.t->checked || (!one.t->rows && !one.silent) || take_known(one.t, was, written)) continue;
        // Two take the place of at most one that is done, so there may be more of them than before.
        for (int k = 0; k < 2; k++) {
            all = more(all, sizes + count, sizeof *all);
            all[sizes + count++] = (Wanted){ .t = one.t, .page = true, .second = k > 0 };
        }
        one.t->sampled = now;
    }
    ok = ok && ask_all(c, all + sizes, count, r);
    free(all);
    return ok;
}

// Takes everything that is known about the tables out of `from` and leaves nothing there.
static void hand_over(Convex *to, Convex *from) {
    to->rows.here = from->rows.here; to->shape.here = from->shape.here;
    to->tables = from->tables; to->count = from->count;
    to->texts = from->texts; to->text_count = from->text_count;
    to->places = from->places; to->place_count = from->place_count;
    to->functions = from->functions; to->function_count = from->function_count;
    to->listed = from->listed; to->told_functions = from->told_functions;
    to->log_cursor = from->log_cursor;
    from->rows.here = from->shape.here = NULL;
    from->tables = NULL; from->texts = NULL; from->places = NULL; from->functions = NULL;
    from->count = from->text_count = from->place_count = from->function_count = 0;
    from->listed = from->told_functions = false;
    from->log_cursor = 0;
}

static bool look(Convex *c, Convex *was, Result *r);

bool convex_look(Convex *c, Result *r) {
    // What was known stays until there is something newer, since somebody may stop this and go on with the old.
    Convex was = { 0 };
    hand_over(&was, c);
    bool ok = look(c, &was, r);
    if (ok) { convex_forget(&was); return true; }
    convex_forget(c);
    hand_over(c, &was);
    return false;
}

static bool look(Convex *c, Convex *was, Result *r) {
    Buf reply = { 0 }, second = { 0 }, args = { 0 };
    Json f[6] = { 0 };
    Asks asks = { 0 };
    // What changes while Convex answers may not be in the answers.
    int64_t began = convex_now();
    args_of(&args, NULL);
    convex_add(&asks, "_system/frontend/getTableMapping", NULL, args.data);
    convex_add(&asks, "_system/frontend/getSchemas", NULL, args.data);
    convex_add(&asks, "_system/frontend/components:list", NULL, "{}");
    convex_add(&asks, "_system/frontend/getVersion", NULL, "{}");
    convex_add(&asks, "_system/cli/tables", NULL, "{\"paginationOpts\":{\"numItems\":8000,\"cursor\":null}}");
    convex_add(&asks, "_system/frontend/fileStorageV2:numFiles", NULL, args.data);
    bool ok = convex_ask(c, &asks, "query", true, &reply, f, r);
    if (ok && json_kind(f[0]) != '{') {
        // Asked by itself, the function says why it did not answer.
        ok = convex_call(c, "query", "_system/frontend/getTableMapping", NULL, args.data, true, &second, &f[0], r) && json_kind(f[0]) == '{';
        if (!ok && r->status == BQL_OK) service_fail(r, BQL_ERROR, "", "Convex did not say which tables there are.");
    }
    if (ok) {
        char *version = json_string(f[3]);
        snprintf(c->version, sizeof c->version, "%s", version ? version : "");
        free(version);
        take_names(c, NULL, "", f[0]);
        take_more_names(c, f[4]);
        take_schema(c, NULL, "", f[1]);
        static const char *const names[] = { "id", "path", "state" };
        if (f[5].p) named(c, "", "_storage")->rows = (uint64_t)strtod(f[5].p, NULL);
        Json list = f[2], g[3];
        if (json_into(&list, '[')) while (ok && json_more(&list, ']')) {
            Json one = json_next(&list), h[3] = { 0 };
            if (!json_fields(&one, names, g, 3)) break;
            char *id = json_string(g[0]), *path = json_string(g[1]);
            if (id && path && *path) {
                args_of(&args, id);
                convex_add(&asks, "_system/frontend/getTableMapping", NULL, args.data);
                convex_add(&asks, "_system/frontend/getSchemas", NULL, args.data);
                convex_add(&asks, "_system/frontend/fileStorageV2:numFiles", NULL, args.data);
                if ((ok = convex_ask(c, &asks, "query", true, &second, h, r))) {
                    take_names(c, id, path, h[0]);
                    take_schema(c, id, path, h[1]);
                    // Most components keep no files, and an empty list of them would only be in the way.
                    uint64_t files = h[2].p ? (uint64_t)strtod(h[2].p, NULL) : 0;
                    if (files) { Table *t = add_system(c, id, path, "_storage"); t->rows = files; t->number = system_number(h[0], "_storage"); }
                }
                c->places = more(c->places, c->place_count, sizeof *c->places);
                c->places[c->place_count++] = (Place){ path, id };
                id = path = NULL;
            }
            free(id);
            free(path);
        }
    }
    ok = ok && sample(c, was, r);
    if (ok) take_news(c);
    for (uint32_t i = 0; ok && i < c->count; i++) { settle(c->tables[i], true); give_words(c->tables[i]); }
    ok = ok && build(c, r);
    free(reply.data);
    free(second.data);
    free(args.data);
    if (!ok) return false;
    c->looked = began;
    c->grown = false;
    return true;
}
