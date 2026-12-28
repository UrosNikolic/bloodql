// Goes through a JSON text without copying it. A `Json` is a place in that text, so a page of rows needs no second one.
#pragma once
#include "pack.h"
#include "read.h"

#include <ctype.h>
#include <string.h>

typedef struct { const char *p, *end; } Json;

static inline char json_kind(Json v) { return v.p && v.p < v.end ? *v.p : 0; }

static inline void json_skip(Json *v) {
    while (v->p < v->end && (*v->p == ',' || *v->p == ':' || isspace((unsigned char)*v->p))) v->p++;
}

// Steps into a list or an object. Then `json_more` says whether there is another value, and steps out behind the last one.
static inline bool json_into(Json *v, char open) {
    if (!v->p) return false;
    json_skip(v);
    if (json_kind(*v) != open) return false;
    v->p++;
    return true;
}

static inline bool json_more(Json *v, char close) {
    json_skip(v);
    if (v->p >= v->end) return false;
    if (*v->p != close) return true;
    v->p++;
    return false;
}

static inline Json json_next(Json *v) {
    json_skip(v);
    const char *from = v->p, *stop = from ? json_over(from, v->end, 0) : NULL;
    if (!stop) { v->p = v->end; return (Json){ 0 }; }
    v->p = stop;
    return (Json){ from, stop };
}

// Whether a string is this word, which has nothing in it that JSON writes in another way.
static inline bool json_is(Json v, const char *word) {
    size_t len = strlen(word);
    return json_kind(v) == '"' && (size_t)(v.end - v.p) == len + 2 && !memcmp(v.p + 1, word, len);
}

// Goes over one object once and keeps the fields with these names. False when it is no object or is broken.
static inline bool json_fields(Json *v, const char *const *names, Json *out, int n) {
    for (int i = 0; i < n; i++) out[i] = (Json){ 0 };
    if (!json_into(v, '{')) return false;
    while (json_more(v, '}')) {
        Json key = json_next(v), value = json_next(v);
        if (!value.p) return false;
        for (int i = 0; i < n; i++) if (json_is(key, names[i])) out[i] = value;
    }
    return v->p[-1] == '}';
}

// One field of an object, or nothing.
static inline Json json_get(Json v, const char *name) {
    Json out;
    json_fields(&v, &name, &out, 1);
    return out;
}

// A string without its quotes, which the caller frees, or null.
static inline char *json_string(Json v) {
    if (json_kind(v) != '"') return NULL;
    Buf out = { 0 };
    json_plain(&out, v.p + 1, (size_t)(v.end - v.p) - 2);
    buf_add(&out, "", 1);
    return out.data;
}
