#include "convex_import.h"
#include "zip.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// Convex takes a file in parts of at least 5 megabytes, except for the last one.
enum { PART = 8 << 20, PIECE = 1 << 18 };

// An empty table and the number that it gets.
typedef struct { char *table; uint32_t number; } Wish;

struct Import {
    Convex *c;
    char *table, *component;
    // The table that the ids belong to, once there was one.
    uint32_t number;
    char *id;
    Wish *wishes;
    uint32_t wish_count;
    Zip zip;
    // Documents that are not packed yet, and what is packed and not sent.
    Buf plain, packed;
    uint64_t sent;
    uint32_t parts;
    bool begun, over;
};

// Takes an id apart. `sure` also adds up its bytes, which are followed by two that say the sum.
static uint32_t number_in(const char *id, size_t n, bool sure) {
    static const char letters[] = "0123456789abcdefghjkmnpqrstvwxyz";
    uint8_t bytes[40];
    size_t count = 0;
    uint32_t bits = 0, have = 0;
    if (n < 31 || n > 37) return 0;
    for (size_t i = 0; i < n; i++) {
        const char *at = id[i] ? strchr(letters, id[i]) : NULL;
        if (!at) return 0;
        bits = bits << 5 | (uint32_t)(at - letters);
        if ((have += 5) >= 8) { bytes[count++] = (uint8_t)(bits >> (have -= 8)); bits &= (1u << have) - 1; }
    }
    // The number comes first, in as many bytes as it needs. Behind it are 16 bytes of its own and 2 to check it by.
    uint64_t number = 0;
    size_t at = 0;
    do number |= (uint64_t)(bytes[at] & 127) << (7 * at); while (at < 4 && bytes[at++] & 128);
    if (bits || count != at + 18 || number > UINT32_MAX) return 0;
    if (sure) {
        uint8_t low = 0, high = 0;
        for (size_t i = 0; i < count - 2; i++) { low = (uint8_t)(low + bytes[i]); high = (uint8_t)(high + low); }
        if (bytes[count - 2] != low || bytes[count - 1] != high) return 0;
    }
    return (uint32_t)number;
}

uint32_t convex_id_number(const char *id, size_t n) { return number_in(id, n, false); }

bool convex_is_id(const char *id, size_t n) { return number_in(id, n, true) != 0; }

Import *convex_import_new(Convex *c, const char *table) {
    Import *i = calloc(1, sizeof *i);
    if (!i) abort();
    i->c = c;
    // A table that is not there yet has no other name than this one.
    const Table *t = convex_table(c, table);
    const char *own = strrchr(table, '/');
    i->table = copy_text(t ? t->name : own ? own + 1 : table);
    if (own) { i->component = copy_text(table); i->component[own - table] = 0; }
    return i;
}

void convex_import_free(Import *i) {
    if (!i) return;
    zip_free(&i->zip);
    free(i->table);
    free(i->component);
    free(i->id);
    for (uint32_t k = 0; k < i->wish_count; k++) free(i->wishes[k].table);
    free(i->wishes);
    free(i->plain.data);
    free(i->packed.data);
    free(i);
}

// Another table whose ids begin with the same number.
static const Table *twin(const Import *i, uint32_t number) {
    for (uint32_t k = 0; k < i->c->count; k++) {
        const Table *t = i->c->tables[k];
        if (!t->system && t->number == number && !strcmp(t->path, i->component ? i->component : "") && strcmp(t->name, i->table)) return t;
    }
    return NULL;
}

bool convex_import_fits(Import *i, uint32_t number, char *why, size_t room) {
    if (!number) snprintf(why, room, "This is no id of Convex.");
    else if (i->number && i->number != number) snprintf(why, room, "This id belongs to another table than the ones before it.");
    else {
        const Table *t = i->number ? NULL : twin(i, number);
        if (t && t->rows) { snprintf(why, room, "The documents of %.80s have ids of the same kind, so this one cannot be kept. Without _id the documents get new ones.", t->as); return false; }
        i->number = number;
        return true;
    }
    return false;
}

uint32_t convex_import_number(const Import *i, const char *table) {
    if (!strcmp(table, i->table)) return i->number;
    for (uint32_t k = 0; k < i->wish_count; k++) if (!strcmp(i->wishes[k].table, table)) return i->wishes[k].number;
    return 0;
}

// Whether one of the tables of this import gets the number.
static bool given(const Import *i, uint32_t number) {
    for (uint32_t k = 0; k < i->wish_count; k++) if (i->wishes[k].number == number) return true;
    return i->number && i->number == number;
}

bool convex_import_wish(Import *i, const char *table, uint32_t number) {
    const Table *t = twin(i, number);
    if ((t && t->rows) || given(i, number) || convex_import_number(i, table)) return false;
    i->wishes = realloc(i->wishes, (i->wish_count + 1) * sizeof *i->wishes);
    if (!i->wishes) abort();
    i->wishes[i->wish_count++] = (Wish){ copy_text(table), number };
    return true;
}

bool convex_import_ask(Convex *c, const char *id, const char *method, const char *what, const char *body, Buf *reply, Result *r) {
    char path[200];
    snprintf(path, sizeof path, "/api/v1/imports%s%s%s", id ? "/" : "", id ? id : "", what);
    int was = c->patience;
    c->patience = 90;
    c->service.web.method = method;
    bool ok = convex_send(c, path, body, false, reply, r);
    c->service.web.method = NULL;
    c->patience = was;
    return ok;
}

static bool ask(Import *i, const char *method, const char *what, const char *body, Buf *reply, Result *r) { return convex_import_ask(i->c, i->id, method, what, body, reply, r); }

static bool send_part(Import *i, Result *r) {
    Web *web = &i->c->service.web;
    char what[40];
    Buf reply = { 0 };
    snprintf(what, sizeof what, "/parts/%u", ++i->parts);
    web->from = fmemopen(i->packed.data, i->packed.len, "rb");
    if (!web->from) abort();
    web->size = i->packed.len;
    web->type = "application/octet-stream";
    bool ok = ask(i, "PUT ", what, "", &reply, r);
    fclose(web->from);
    web->from = NULL;
    web->type = NULL;
    i->sent += i->packed.len;
    i->packed.len = 0;
    free(reply.data);
    return ok;
}

static void entry(Import *i, const char *table, const char *file) {
    char name[200];
    snprintf(name, sizeof name, "%.100s/%s", table, file);
    zip_begin(&i->zip, &i->packed, i->sent, name);
}

static bool begin(Import *i, Result *r) {
    Buf body = { 0 }, reply = { 0 };
    // Whoever put a document in meanwhile keeps it, since Convex then takes none of these.
    buf_say(&body, "{\"format\":\"zip\",\"mode\":\"requireEmpty\"");
    if (i->component) { buf_say(&body, ",\"componentPath\":"); convex_text(&body, i->component); }
    buf_say(&body, "}");
    buf_add(&body, "", 1);
    bool ok = ask(i, "POST ", "", body.data, &reply, r);
    if (ok) {
        i->id = json_string(json_get((Json){ reply.data, reply.data + reply.len }, "importId"));
        if (!i->id || strlen(i->id) > 100 || i->id[strspn(i->id, "0123456789abcdefghijklmnopqrstuvwxyz")]) { free(i->id); i->id = NULL; ok = service_fail(r, BQL_ERROR, "", "Convex did not begin the import."); }
    }
    free(body.data);
    free(reply.data);
    if (!ok) return false;
    i->begun = true;
    // This says that every value stands there as Convex writes it, so that whole numbers and bytes stay what they are.
    static const char uniform[] = "\"uniform\"\n";
    entry(i, i->table, "generated_schema.jsonl");
    zip_some(&i->zip, &i->packed, uniform, sizeof uniform - 1, true);
    entry(i, i->table, "documents.jsonl");
    return true;
}

// Everywhere else a number of JSON is a number. In such a file one without a dot would become an int64, so all get one.
static void with_dots(Buf *out, const char *p, const char *end) {
    const char *from = p;
    bool text = false;
    while (p < end) {
        if (*p == '"') text = !text;
        else if (text && *p == '\\') p++;
        else if (!text && (*p == '-' || (*p >= '0' && *p <= '9'))) {
            bool dot = false;
            for (; p < end && *p != ',' && *p != '}' && *p != ']' && *p != ' '; p++) dot = dot || *p == '.' || *p == 'e' || *p == 'E';
            buf_add(out, from, (size_t)(p - from));
            if (!dot) buf_say(out, ".0");
            from = p;
            continue;
        }
        p++;
    }
    buf_add(out, from, (size_t)(end - from));
}

bool convex_import_rows(Import *i, const Load *l, Result *r) {
    if (!i->begun && !begin(i, r)) return false;
    for (uint32_t k = l->from; k < l->from + l->many; k++) {
        with_dots(&i->plain, l->rows.data + l->starts[k], l->rows.data + l->starts[k + 1]);
        buf_say(&i->plain, "\n");
        if (i->plain.len < PIECE) continue;
        zip_some(&i->zip, &i->packed, i->plain.data, i->plain.len, false);
        i->plain.len = 0;
        if (i->packed.len >= PART && !send_part(i, r)) return false;
    }
    return true;
}

static void whole_entry(Import *i, const char *table, const Buf *what) {
    entry(i, table, "documents.jsonl");
    zip_some(&i->zip, &i->packed, what ? what->data : "", what ? what->len : 0, true);
}

// Says which numbers the tables get. An empty one that has one of them now gets another, when it is part of the import.
static void add_numbers(Import *i) {
    Buf list = { 0 };
    for (uint32_t k = 0; k <= i->wish_count; k++) {
        const char *name = k ? i->wishes[k - 1].table : i->table;
        uint32_t number = k ? i->wishes[k - 1].number : i->number;
        if (!number) continue;
        buf_say(&list, "{\"name\":");
        convex_text(&list, name);
        convex_say(&list, ",\"id\":%u}\n", number);
        if (k) whole_entry(i, name, NULL);
    }
    if (list.len) whole_entry(i, "_tables", &list);
    free(list.data);
    for (uint32_t k = 0; k < i->c->count; k++) {
        const Table *t = i->c->tables[k];
        if (t->system || !t->number || t->rows || strcmp(t->path, i->component ? i->component : "") || !given(i, t->number) || convex_import_number(i, t->name) || !strcmp(t->name, i->table)) continue;
        whole_entry(i, t->name, NULL);
    }
}

// Whether the plan is what was asked for. Nothing that is there may go.
static bool harmless(Json tables) {
    static const char *const names[] = { "existingDocuments", "documentsToDelete" };
    if (!json_into(&tables, '[')) return false;
    while (json_more(&tables, ']')) {
        Json one = json_next(&tables), f[2];
        if (!json_fields(&one, names, f, 2)) return false;
        for (int k = 0; k < 2; k++) if (!f[k].p || strtod(f[k].p, NULL) != 0) return false;
    }
    return true;
}

bool convex_import_failed(Json error, Result *r) {
    char *text = json_string(json_get(error, "message"));
    static const char head[] = "Hit an error while importing:\n";
    const char *say = text && !strncmp(text, head, sizeof head - 1) ? text + sizeof head - 1 : text;
    if (say && strstr(say, "have duplicate _id fields")) say = "Two documents have the same _id, so none of them went in.";
    if (say && !strcmp(say, "Import canceled")) say = "This was cancelled, so nothing was changed.";
    if (!say || !convex_against_schema(say, r)) service_fail(r, BQL_ERROR, "", say && *say ? say : "Convex did not finish the import, so none of the documents are in.");
    free(text);
    return false;
}

bool convex_import_forget(Convex *c, const char *id) {
    Session *s = c->session;
    pthread_mutex_lock(&s->lock);
    bool was = s->cancelled, done = false, gone = false;
    if (!s->closing) s->cancelled = false;
    pthread_mutex_unlock(&s->lock);
    Buf reply = { 0 };
    for (int k = 0; !gone && !done && k < 100; k++) {
        Result *own = result_new();
        if (!k) convex_import_ask(c, id, "POST ", "/cancel", "{}", &reply, own);
        result_forget(own);
        if (!convex_import_ask(c, id, "GET ", "", NULL, &reply, own)) k += 10;
        else {
            Json state = json_get((Json){ reply.data, reply.data + reply.len }, "state");
            done = json_is(state, "completed");
            gone = json_is(state, "failed") || json_is(state, "canceled") || json_is(state, "cancelled");
        }
        result_drop(own);
        if (!gone && !done) nanosleep(&(struct timespec){ .tv_nsec = 100000000 }, NULL);
    }
    free(reply.data);
    pthread_mutex_lock(&s->lock);
    if (was) s->cancelled = true;
    pthread_mutex_unlock(&s->lock);
    return done;
}

static bool finish(Import *i, Result *r) {
    char body[100];
    Buf reply = { 0 };
    zip_some(&i->zip, &i->packed, i->plain.data ? i->plain.data : "", i->plain.len, true);
    i->plain.len = 0;
    add_numbers(i);
    zip_close(&i->zip, &i->packed, i->sent);
    bool ok = send_part(i, r);
    snprintf(body, sizeof body, "{\"partCount\":%u,\"totalBytes\":%llu}", i->parts, (unsigned long long)i->sent);
    ok = ok && ask(i, "POST ", "/complete_upload", body, &reply, r);
    bool agreed = false;
    for (int times = 0; ok; times++) {
        static const char *const names[] = { "state", "plan", "error" };
        Json f[3] = { 0 }, all;
        if (!(ok = ask(i, "GET ", "", NULL, &reply, r))) break;
        all = (Json){ reply.data, reply.data + reply.len };
        json_fields(&all, names, f, 3);
        if (json_is(f[0], "completed")) { i->over = true; break; }
        if (json_is(f[0], "failed")) { i->over = true; ok = convex_import_failed(f[2], r); break; }
        if (json_is(f[0], "awaiting_confirmation") && !agreed) {
            if (!harmless(json_get(f[1], "tables"))) { ok = service_fail(r, BQL_ERROR, "", "Somebody put documents into the table meanwhile. Ids can only be kept in an empty one, so nothing was changed."); break; }
            if (!(ok = ask(i, "POST ", "/confirm", "{}", &reply, r))) break;
            agreed = true;
            continue;
        }
        if (i->c->session->cancelled) { ok = service_fail(r, BQL_CANCELLED, "", "Stopped."); break; }
        // Small ones are done at once, and long ones need no question every moment.
        nanosleep(&(struct timespec){ .tv_nsec = (times < 10 ? 20 : times < 40 ? 100 : 400) * 1000000L }, NULL);
    }
    free(reply.data);
    return ok;
}

bool convex_import_end(Import *i, bool keep, Result *r) {
    // Without any documents there is nothing to bring.
    if (!i->begun) return keep;
    bool ok = keep && finish(i, r);
    if (!ok && !i->over && convex_import_forget(i->c, i->id)) {
        // All of it was in before Convex heard that it should stop.
        result_forget(r);
        ok = true;
    }
    i->over = true;
    return ok;
}
