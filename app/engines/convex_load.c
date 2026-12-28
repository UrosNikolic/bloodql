// Rows from a file into Convex. Every row becomes a document, and what a field may hold comes from the schema of the
// project. All of them are held against it before the first one leaves, since Convex cannot take any back.
#include "convex.h"
#include "convex_import.h"
#include "load.h"
#include "cross.h"

#include <math.h>
#include <pthread.h>
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>

// How many documents go in one request, how much of them, and how many requests are on their way at the same time.
enum { TOGETHER = 4096, HEAVY = 6 << 20, LINES = 8 };

// A kind of our own, for a field that can have more than one of the usual ones.
enum { KIND_MIXED = 100 };

typedef struct {
    // The fields that the values go to, in the order of the targets, with room for those that are new.
    Field *fields;
    // For fields that hold numbers until one of them is too long for that. Then all of them are an int64.
    bool *grows;
    // Whether the schema has a word in it, so that everything else is refused.
    bool strict;
    char *table, *component;
    // One for each request at the same time, and how many of them there are.
    Convex lines[LINES];
    uint32_t count;
    // Where the documents go when they keep their ids or their times, or null.
    Import *import;
    // The tables of the other Convex that the documents come from, each on a line with its number, or null.
    char *names;
    // An id may ask for its table to get another number.
    bool wishing;
} Into;

#define NUMBER_OR_INT64 "number or int64"

static uint32_t kinds_of(const char *word) {
    static const struct { const char *name; uint32_t kinds; } all[] = { { "string", IS_TEXT }, { "number", IS_REAL }, { "int64", IS_WHOLE }, { "boolean", IS_YES }, { "bytes", IS_BYTES },
        { NUMBER_OR_INT64, IS_REAL },
        { "array", IS_LIST }, { "object", IS_OBJECT } };
    for (size_t i = 0; i < sizeof all / sizeof *all; i++) if (!strcasecmp(all[i].name, word)) return all[i].kinds;
    return IS_ANY;
}

static char *plain_name(const char *sql) {
    if (*sql != '"') return copy_text(sql);
    Buf out = { 0 };
    for (const char *p = sql + 1; *p && (*p != '"' || p[1] == '"'); p++) { buf_add(&out, p, 1); if (*p == '"') p++; }
    buf_add(&out, "", 1);
    return out.data;
}

// Whether the schema only asks for a kind of value here, and not for certain ones of them.
static bool only_kind(Json type) {
    static const char *const all[] = { "string", "number", "bigint", "boolean", "bytes" };
    Json is = json_get(type, "type");
    for (size_t i = 0; i < sizeof all / sizeof *all; i++) if (json_is(is, all[i])) return true;
    return !type.p;
}

static bool convex_load_know(Session *s, Load *l, Result *r) {
    Convex *c = s->conn;
    // Whether a table is empty, and which number it has, decides what can go in, and another session may have changed that.
    if (convex_stale(c) && !convex_look(c, r)) return false;
    Into *in = calloc(1, sizeof *in);
    if (!in) abort();
    l->own = in;
    char why[700], *name = plain_name(l->table);
    const Table *t = convex_table(c, name);
    bool ok = true;
    if (t && t->system) ok = service_fail(r, BQL_ERROR, "", t->files ? "Convex keeps this table itself. Files are added one by one." : "Convex keeps this table itself, so nothing can be put into it.");
    if (!t && !*l->before) { snprintf(why, sizeof why, "There is no table %.200s any more.", name); ok = service_fail(r, BQL_ERROR, "42P01", why); }
    in->strict = t && t->checked;
    in->fields = calloc(l->count + 1, sizeof *in->fields);
    in->grows = calloc(l->count + 1, sizeof *in->grows);
    if (!in->fields || !in->grows) abort();
    for (uint32_t i = 0; ok && i < l->count; i++) {
        Target *to = &l->targets[i];
        const Field *had = t ? convex_field(t, to->plain, strlen(to->plain)) : NULL;
        Field *f = &in->fields[i];
        if (!strcmp(to->plain, "_id") || !strcmp(to->plain, "_creationTime")) {
            if (t && t->rows) { snprintf(why, sizeof why, "%.200s has documents already, and Convex only keeps the ids and times of others in an empty table. Leave out _id and _creationTime, and it gives new ones.", name); ok = service_fail(r, BQL_ERROR, "", why); break; }
            *f = (Field){ .name = (char *)to->plain, .as = (char *)to->plain, .holds = to->plain[1] == 'i' ? IS_TEXT : IS_REAL, .optional = true };
            // An id is looked at, like everything that is not simply taken.
            to->kind = to->plain[1] == 'i' ? KIND_MIXED : KIND_REAL;
            to->type = "int64";
            to->bits = 64;
            to->below = true;
            to->digits = 0;
            to->length = 0;
            to->required = false;
            if (!in->import) in->import = convex_import_new(c, name);
            continue;
        }
        if (*to->plain == '_') { snprintf(why, sizeof why, "Convex sets %.200s by itself. Names that begin with _ are its own.", to->plain); ok = service_fail(r, BQL_ERROR, "", why); break; }
        if (!had && in->strict) { snprintf(why, sizeof why, "The schema of the project has no field \"%.200s\" in %.200s. Add it to convex/schema.ts and deploy that first.", to->plain, name); ok = service_fail(r, BQL_ERROR, "schema", why); break; }
        if (had) *f = *had;
        else *f = (Field){ .name = (char *)to->plain, .as = (char *)to->plain, .holds = kinds_of(to->type), .optional = true };
        // What the documents showed so far is no rule. A type that a person chose is one.
        if (had && !in->strict) { f->optional = true; if (kinds_of(to->type) != IS_ANY) f->holds = kinds_of(to->type); else if (!f->type.p) f->holds = IS_ANY; }
        uint32_t only = f->holds & ~(uint32_t)IS_NULL;
        to->kind = only == IS_TEXT ? KIND_TEXT : only == IS_REAL ? KIND_REAL : only == IS_WHOLE ? KIND_WHOLE : only == IS_YES ? KIND_BOOL : only == IS_BYTES ? KIND_BYTES : KIND_MIXED;
        if (in->strict && !only_kind(f->type)) to->kind = KIND_MIXED;
        in->grows[i] = to->kind == KIND_REAL && !in->strict && !strcasecmp(to->type, NUMBER_OR_INT64);
        if (in->grows[i]) l->ahead = true;
        to->type = "int64";
        to->bits = 64;
        to->below = true;
        to->digits = 0;
        to->length = 0;
        to->required = false;
    }
    free(name);
    return ok;
}

static void convex_load_over(Load *l) {
    Into *in = l->own;
    if (!in) return;
    for (uint32_t i = 0; i < in->count; i++) if (in->lines[i].session) service_disconnect(l->s, &in->lines[i].service);
    free(in->fields);
    free(in->grows);
    free(in->table);
    free(in->component);
    convex_import_free(in->import);
    free(in->names);
    free(in);
    l->own = NULL;
}

// ---- values

static Buf *begin_value(Load *l, uint32_t at) {
    const Into *in = l->own;
    if (l->rows.data[l->rows.len - 1] != '{') buf_say(&l->rows, ",");
    convex_text(&l->rows, in->fields[at].name);
    buf_say(&l->rows, ":");
    return &l->rows;
}

// Whether an id can stand where the schema wants one of this table. Ids of another deployment only can when the table gets
// the number that it has there, which needs an empty one.
static bool id_fits(void *who, const char *id, const char *table) {
    Load *l = who;
    Into *in = l->own;
    const Convex *c = l->s->conn;
    uint32_t number = convex_id_number(id, strlen(id));
    if (!number) return false;
    char *own = plain_name(l->table), *slash = strrchr(own, '/');
    size_t path = slash ? (size_t)(slash - own) : 0;
    const Table *t = NULL;
    for (uint32_t i = 0; !t && i < c->count; i++) if (!strcmp(c->tables[i]->name, table) && strlen(c->tables[i]->path) == path && !strncmp(c->tables[i]->path, own, path)) t = c->tables[i];
    free(own);
    uint32_t gets = in->import ? convex_import_number(in->import, table) : 0;
    if (gets) return gets == number;
    // What is not known is left to Convex.
    if (!t || !t->number || t->number == number) return true;
    if (!in->names && is_cross(l->src->path)) in->names = cross_told(l->src->path);
    if (in->names) {
        char line[200];
        snprintf(line, sizeof line, "\n%u %.150s\n", number, t->as);
        if (!strstr(in->names, line)) return false;
    }
    return in->wishing && in->import && !t->rows && convex_import_wish(in->import, table, number);
}

// Such as "new", "paid" or "shipped". False when the schema allows more than single values.
static bool listed(Buf *out, Json type) {
    uint32_t count = 0;
    if (!json_is(json_get(type, "type"), "union")) return false;
    for (int turn = 0; turn < 2; turn++) {
        Json all = json_get(type, "value");
        uint32_t at = 0;
        if (!json_into(&all, '[')) return false;
        for (; json_more(&all, ']'); at++) {
            Json one = json_next(&all), is = json_get(one, "type");
            bool nothing = json_is(is, "null");
            if (!nothing && !json_is(is, "literal")) return false;
            if (!turn) { count++; continue; }
            if (at) buf_say(out, at + 1 == count ? " or " : ", ");
            if (nothing) buf_say(out, "null"); else convex_plain(out, json_get(one, "value"), one);
        }
    }
    return count > 0;
}

// Whether the schema lets a value like this into the field, which starts at `from` in what is held.
static const char *held_against(Load *l, uint32_t at, size_t from, char *why, size_t room) {
    Into *in = l->own;
    const Field *f = &in->fields[at];
    if (in->import && !strcmp(f->name, "_id")) {
        // The value is a text of JSON, and an id has nothing in it that would be written in another way.
        size_t n = l->rows.len - from;
        return n > 2 && convex_import_fits(in->import, convex_id_number(l->rows.data + from + 1, n - 2), why, room) ? NULL : why;
    }
    if (!in->strict || !f->type.p) return NULL;
    Json v = { l->rows.data + from, l->rows.data + l->rows.len };
    const Ids ids = { id_fits, l };
    // A field for ids of several tables takes the one that fits as it is, before any table gets another number.
    in->wishing = false;
    bool fits = convex_allows(v, f->type, &ids);
    in->wishing = true;
    if (fits || convex_allows(v, f->type, &ids)) return NULL;
    if (convex_allows(v, f->type, NULL)) {
        snprintf(why, room, "This id is from another deployment or another table, so the schema does not allow it here.");
        return why;
    }
    Buf type = { 0 };
    // A list of values is said as one, since nobody has to know how the schema writes it.
    if (!listed(&type, f->type)) convex_type_text(&type, f->type, 0);
    buf_add(&type, "", 1);
    // A long one would only hide what is wrong.
    if (type.len < 120) snprintf(why, room, "The schema only allows %s.", type.data);
    else snprintf(why, room, "The schema does not allow this value here.");
    free(type.data);
    return why;
}

// A date in a field of numbers is one of the kind that Date.now() gives, the milliseconds since 1970.
static bool as_time(const char *p, size_t n, int order, int64_t *micros) {
    int kind;
    char day[48];
    bool zone;
    if (!read_when(p, n, order, &kind, day) && (order == ORDER_YEAR || !read_when(p, n, ORDER_YEAR, &kind, day))) return false;
    if (strlen(day) == 10) memcpy(day + 10, " 00:00:00", 10);
    return read_stamp(day, strlen(day), micros, &zone);
}

static const char *convex_fit(Load *l, uint32_t at, const Target *t, const Cell *c, bool *mine, char *why, size_t room) {
    const Into *in = l->own;
    const Field *f = &in->fields[at];
    // Another database has nulls where a document has no such field, and its values are told apart like those of JSON.
    bool cross = is_cross(l->src->path), json = (l->src->form == FORM_JSON || l->src->form == FORM_LINES) && (!cross || l->src->exact);
    const char *p = c && c->data ? c->data : "", *no = NULL;
    size_t n = c ? c->len : 0;
    // In a file nobody can tell an empty value from none. A database can, where its column keeps texts, JSON or bytes.
    bool as_is = json || t->kind == KIND_TEXT || (cross && (t->kind == KIND_BYTES || (t->kind == KIND_MIXED && t->order == TEXT_IS_TEXT)));
    *mine = true;
    if (!at) buf_say(&l->rows, "{");
    if (c && !c->null && !as_is) while (n && (*p == ' ' || *p == '\t')) { p++; n--; }
    if (c && !c->null && !as_is) while (n && (p[n - 1] == ' ' || p[n - 1] == '\t')) n--;
    bool null = !c || c->null || (!n && !as_is), said = json && c && c->null && c->raw;
    if (null) {
        // JSON tells a null from a field that is not there, and so does Convex. A CSV only has empty places.
        if (said && ((f->holds & IS_NULL) || !in->strict)) buf_say(begin_value(l, at), "null");
        else if (f->optional) {}
        else if (f->holds & IS_NULL) buf_say(begin_value(l, at), "null");
        else if (c && !json && t->kind == KIND_TEXT) { size_t from; begin_value(l, at); from = l->rows.len; buf_say(&l->rows, "\"\""); no = held_against(l, at, from, why, room); }
        else no = "The schema wants a value here.";
    } else if (t->kind == KIND_MIXED || (json && c->raw)) {
        begin_value(l, at);
        size_t from = l->rows.len;
        if (!json && !good_letters((const uint8_t *)p, n)) return "These bytes are not text in UTF-8. A field of bytes takes them.";
        if (!convex_read(&l->rows, p, n, json || cross ? c->raw ? 1 : 2 : 0, f, why, room)) return why;
        no = held_against(l, at, from, why, room);
    } else {
        int64_t micros;
        if (t->kind == KIND_REAL || t->kind == KIND_WHOLE) {
            // JavaScript would round such a number, and nobody would see it.
            size_t from = *p == '-' || *p == '+', digits = from;
            while (digits < n && isdigit((unsigned char)p[digits])) digits++;
            if (t->kind == KIND_REAL && digits == n && n - from > 15 && n < 40) {
                char whole[48], back[400];
                snprintf(whole, sizeof whole, "%s%.*s", *p == '-' ? "-" : "", (int)(n - from), p + from);
                snprintf(back, sizeof back, "%.0f", strtod(whole, NULL));
                if (strcmp(whole, back) && in->grows[at] && l->trying) {
                    l->targets[at].kind = KIND_WHOLE;
                    in->fields[at].holds = IS_WHOLE | (in->fields[at].holds & IS_NULL);
                } else if (strcmp(whole, back)) return "A number of Convex would round this. An int64 or a string does not.";
            }
            if (digits < n && n >= 8 && !c->raw && as_time(p, n, t->order, &micros)) {
                begin_value(l, at);
                // Convex counts the time of a document in parts of a millisecond as well.
                if (t->kind == KIND_REAL) convex_real(&l->rows, (double)micros / 1000); else convex_whole(&l->rows, micros / 1000 - (micros % 1000 < 0));
                goto done;
            }
        }
        *mine = false;
        return NULL;
    }
done:
    if (at + 1 == l->count) buf_say(&l->rows, "}");
    return no;
}

static void convex_put(Load *l, uint32_t at, int as, const char *p, size_t n) {
    begin_value(l, at);
    char small[128];
    snprintf(small, sizeof small, "%.*s", (int)(n < 127 ? n : 127), p ? p : "");
    switch (as == LOAD_NULL ? -1 : l->targets[at].kind) {
        case -1: buf_say(&l->rows, "null"); break;
        case KIND_REAL: convex_real(&l->rows, *small == 'N' ? (double)NAN : strstr(small, "Inf") ? *small == '-' ? -(double)INFINITY : (double)INFINITY : strtod(small, NULL)); break;
        case KIND_WHOLE: convex_whole(&l->rows, strtoll(small, NULL, 10)); break;
        case KIND_BOOL: buf_say(&l->rows, *small == '1' ? "true" : "false"); break;
        case KIND_BYTES: convex_bytes(&l->rows, (const unsigned char *)p, n); break;
        default: json_text(&l->rows, p, n);
    }
    if (at + 1 == l->count) buf_say(&l->rows, "}");
}

// ---- sending

// Drops the table that was made for this. `sure` when it was made, since a stop may come before Convex says so. What was on
// its way then can still arrive, and a document makes its table by itself, so there is a second look.
static bool take_away(Session *s, Load *l, bool sure) {
    Convex *c = s->conn;
    pthread_mutex_lock(&s->lock);
    bool was = s->cancelled, gone = false;
    if (!s->closing) s->cancelled = false;
    pthread_mutex_unlock(&s->lock);
    char *name = plain_name(l->table);
    // How many looks in a row found nothing. A busy server takes a while to do what it was asked before the stop.
    int calm = 0;
    for (int i = 0; i < 12 && calm < 4; i++) {
        Result *undo = result_new();
        bool ok = convex_look(c, undo);
        const Table *t = ok ? convex_table(c, name) : NULL;
        gone = ok && !t;
        // Without an answer to go by, only an empty one can be ours.
        if (t && !sure && t->rows) i = 12;
        else if (t && convex_table_made(c, l->undo, undo, &ok) && ok) sure = gone = true;
        calm = gone && !t ? calm + 1 : 0;
        result_drop(undo);
        if (!was && gone) break;
        if (calm < 4 && i < 11) nanosleep(&(struct timespec){ .tv_nsec = 120000000 }, NULL);
    }
    free(name);
    c->looked = 0;
    pthread_mutex_lock(&s->lock);
    if (was) s->cancelled = true;
    pthread_mutex_unlock(&s->lock);
    return gone;
}

static bool convex_load_begin(Session *s, Load *l, Result *r) {
    Convex *c = s->conn;
    Into *in = l->own;
    // The question before this one may only have read.
    c->reading = c->trial = c->together = false;
    if (*l->before) {
        bool ok = false;
        if (!convex_table_made(c, l->before, r, &ok) || !ok) {
            if (r->status != BQL_ERROR && *l->undo) take_away(s, l, false);
            return false;
        }
        l->made = true;
        if (!convex_look(c, r)) { if (*l->undo) take_away(s, l, true); return false; }
    }
    char *name = plain_name(l->table);
    const Table *t = convex_table(c, name);
    free(name);
    if (!t) return service_fail(r, BQL_ERROR, "42P01", "The table is not there any more.");
    in->table = copy_text(t->name);
    // A deployment only takes so much a second, and an import can wait for its turn.
    for (int i = 0; i < LINES; i++) in->lines[i].patience = 90;
    in->component = t->component ? copy_text(t->component) : NULL;
    // The cloud works on several at the same time. A server on one computer is only slowed down by that.
    const char *host = c->service.address.host, *cloud = ".convex.cloud";
    size_t n = strlen(host), m = strlen(cloud);
    in->count = n > m && !strcasecmp(host + n - m, cloud) ? LINES : 2;
    return true;
}

typedef struct { Load *l; Convex *line; uint32_t from, many; Result *r; bool ok, fatal; } Batch;

static void *send_batch(void *arg) {
    Batch *b = arg;
    const Load *l = b->l;
    const Into *in = l->own;
    Buf args = { 0 }, reply = { 0 };
    Json value;
    buf_say(&args, "{\"componentId\":");
    convex_text(&args, in->component);
    buf_say(&args, ",\"table\":");
    convex_text(&args, in->table);
    buf_say(&args, ",\"documents\":[");
    for (uint32_t i = 0; i < b->many; i++) {
        size_t from = l->starts[b->from + i];
        if (i) buf_say(&args, ",");
        buf_add(&args, l->rows.data + from, l->starts[b->from + i + 1] - from);
    }
    buf_say(&args, "]}");
    buf_add(&args, "", 1);
    b->ok = convex_call(b->line, "mutation", "_system/frontend/addDocument", NULL, args.data, false, &reply, &value, b->r);
    // What Convex says about a document comes with a good answer. Anything else would meet the next one as well.
    b->fatal = !b->ok && (b->r->status != BQL_ERROR || (b->line->service.web.code != 200 && b->line->service.web.code != 560) || (b->r->error && strstr(b->r->error, "paused")));
    free(args.data);
    free(reply.data);
    return NULL;
}

static void line_ready(Session *s, const Convex *c, Convex *line) {
    if (line->session) return;
    line->session = s;
    line->service.about = c->service.about;
    line->service.address = c->service.address;
    line->service.web.wire.fd = -1;
    // Whether a request that left was done has to be known, also when the person stops.
    line->service.held = true;
}

static bool convex_load_send(Session *s, Load *l, Result *r) {
    Into *in = l->own;
    if (in->import) { l->fatal = !convex_import_rows(in->import, l, r); return !l->fatal; }
    Batch all[LINES] = { 0 };
    pthread_t threads[LINES];
    bool runs[LINES] = { 0 };
    uint32_t count = 0, at = 0;
    while (count < in->count && at < l->many) {
        uint32_t n = 0;
        size_t from = l->starts[l->from + at];
        while (at + n < l->many && n < TOGETHER && (!n || l->starts[l->from + at + n + 1] - from <= HEAVY)) n++;
        line_ready(s, s->conn, &in->lines[count]);
        all[count] = (Batch){ .l = l, .line = &in->lines[count], .from = l->from + at, .many = n, .r = result_new() };
        at += n;
        count++;
    }
    // Whatever is left over comes with the next call.
    l->many = at;
    for (uint32_t i = 1; i < count; i++) runs[i] = !pthread_create(&threads[i], NULL, send_batch, &all[i]);
    send_batch(&all[0]);
    for (uint32_t i = 1; i < count; i++) if (runs[i]) pthread_join(threads[i], NULL); else send_batch(&all[i]);
    bool ok = true;
    for (uint32_t i = 0; i < count; i++) {
        Batch *b = &all[i];
        if (ok && b->ok) l->done += b->many;
        else if (b->ok) {
            // It overtook the one that did not fit, so it must not go again.
            memset(l->gone + b->from, 1, b->many);
            l->in += b->many;
        } else if (ok) {
            ok = false;
            l->many = l->done + b->many;
            service_fail(r, b->r->status, b->r->code ? b->r->code : "", b->r->error ? b->r->error : "Convex refused this.");
            // Smaller parts would find the row, and those before it would be in for good. The reason tells which value it is.
            l->fatal = b->fatal || (!l->skip && !*l->undo);
        } else if (b->fatal) l->fatal = true;
        result_drop(b->r);
    }
    return ok;
}

static bool convex_load_end(Session *s, Load *l, Result *r, bool keep) {
    Convex *c = s->conn;
    // The documents are counted again, and their fields looked at, when somebody asks next.
    c->looked = 0;
    convex_touch(c);
    Into *in = l->own;
    // Until its end nothing of an import is in the table.
    if (in->import && !(keep = convex_import_end(in->import, keep, r))) l->in = 0;
    if (!keep && l->in && !*l->undo && r->status == BQL_ERROR && r->error) {
        Buf why = { 0 };
        convex_say(&why, "%s %llu %s in before that, and Convex cannot take them back.", r->error, (unsigned long long)l->in, l->in == 1 ? "document went" : "documents went");
        buf_add(&why, "", 1);
        free(r->error);
        r->error = why.data;
    }
    if (keep || !l->made || !*l->undo) return keep;
    if (take_away(s, l, true)) l->in = 0;
    else service_fail(r, BQL_ERROR, "undo", "Convex could not remove the new table. Check it before trying again.");
    return keep;
}

const Loader convex_loader = { .bytes = 32 << 20, .rows = LINES * TOGETHER, .as = 'x', .begin = convex_load_begin, .send = convex_load_send, .end = convex_load_end,
    .know = convex_load_know, .over = convex_load_over, .fit = convex_fit, .put = convex_put };
