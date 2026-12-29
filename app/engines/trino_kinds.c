// Lists, maps and rows of Trino, which come and go as JSON. JSON becomes no date and no uuid there, a list of bytes would keep
// the letters that stand for them, and JSON inside of a list would be a text. So the way depends on what is inside.
#include "trino.h"
#include "walk.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

typedef struct { const char *p; size_t n; } Kind;

static bool begins(Kind k, const char *with) { size_t n = strlen(with); return k.n >= n && !strncasecmp(k.p, with, n); }

static Kind trimmed(Kind k) {
    while (k.n && isspace((unsigned char)*k.p)) { k.p++; k.n--; }
    while (k.n && isspace((unsigned char)k.p[k.n - 1])) k.n--;
    return k;
}

// What stands between the brackets of `array(…)` and the like.
static Kind within(Kind k) {
    const char *open = memchr(k.p, '(', k.n);
    if (!open || k.p[k.n - 1] != ')') return (Kind){ k.p, 0 };
    return (Kind){ open + 1, (size_t)(k.p + k.n - 1 - (open + 1)) };
}

// Takes the part before the next comma, which can hold brackets and names in quotes.
static bool next(Kind *rest, Kind *part) {
    if (!rest->n) return false;
    size_t i = 0;
    int deep = 0;
    bool quoted = false;
    for (; i < rest->n; i++) {
        char c = rest->p[i];
        if (c == '"') quoted = !quoted;
        else if (quoted) continue;
        else if (c == '(') deep++;
        else if (c == ')') deep--;
        else if (c == ',' && !deep) break;
    }
    *part = trimmed((Kind){ rest->p, i });
    if (i < rest->n) i++;
    rest->p += i;
    rest->n -= i;
    return true;
}

// The type of a field, whose name may stand before it.
static Kind field(Kind part, Kind *name) {
    *name = (Kind){ part.p, 0 };
    size_t i = 0;
    if (part.n && *part.p == '"') {
        for (i = 1; i < part.n; i++) if (part.p[i] == '"') { if (i + 1 < part.n && part.p[i + 1] == '"') i++; else break; }
        i++;
    } else {
        while (i < part.n && (isalnum((unsigned char)part.p[i]) || part.p[i] == '_' || (unsigned char)part.p[i] >= 128)) i++;
        if (i == part.n || part.p[i] != ' ') return part;
        Kind after = trimmed((Kind){ part.p + i, part.n - i });
        // Types of several words.
        if (begins(after, "with ") || begins(after, "without ") || (begins(part, "double ") && begins(after, "precision")) ||
            (begins(part, "interval ") && (begins(after, "day") || begins(after, "year") || begins(after, "month") || begins(after, "hour") || begins(after, "minute") || begins(after, "second")))) return part;
    }
    if (i >= part.n) return part;
    *name = (Kind){ part.p, i };
    return trimmed((Kind){ part.p + i, part.n - i });
}

// Whether the values inside need more than a cast.
static bool special(Kind k) {
    k = trimmed(k);
    if (begins(k, "json") || begins(k, "varbinary")) return true;
    if (!begins(k, "array(") && !begins(k, "map(") && !begins(k, "row(")) return false;
    Kind rest = within(k), part, name;
    bool row = begins(k, "row(");
    while (next(&rest, &part)) if (special(row ? field(part, &name) : part)) return true;
    return false;
}

// Writes the type with every name in quotes, since an answer writes `Zed` without them and that would mean `zed` in a statement.
// With `texts` there are texts where JSON has no such value.
static void spelled(Buf *out, Kind k, bool texts) {
    k = trimmed(k);
    bool row = begins(k, "row(");
    if (row || begins(k, "array(") || begins(k, "map(")) {
        buf_say(out, row ? "row(" : begins(k, "map(") ? "map(" : "array(");
        Kind rest = within(k), part, name;
        for (bool first = true; next(&rest, &part); first = false) {
            if (!first) buf_say(out, ", ");
            if (row) {
                part = field(part, &name);
                bool bare = name.n && *name.p != '"';
                if (bare) buf_say(out, "\"");
                buf_add(out, name.p, name.n);
                if (name.n) buf_say(out, bare ? "\" " : " ");
            }
            spelled(out, part, texts);
        }
        buf_say(out, ")");
        return;
    }
    static const char *const same[] = { "boolean", "tinyint", "smallint", "integer", "bigint", "real", "double", "decimal" };
    for (size_t i = 0; texts && i < sizeof same / sizeof *same; i++) if (begins(k, same[i])) texts = false;
    if (texts) buf_say(out, "varchar"); else buf_add(out, k.p, k.n);
}

static void turned(Buf *out, const char *from, Kind k, int deep) {
    k = trimmed(k);
    if (!special(k)) { buf_say(out, "cast("); buf_say(out, from); buf_say(out, " as "); spelled(out, k, false); buf_say(out, ")"); return; }
    if (begins(k, "json")) { buf_say(out, "json_parse("); buf_say(out, from); buf_say(out, ")"); return; }
    if (begins(k, "varbinary")) { buf_say(out, "from_base64("); buf_say(out, from); buf_say(out, ")"); return; }
    char one[80];
    Kind rest = within(k), part, name;
    if (begins(k, "row(")) {
        buf_say(out, "if("); buf_say(out, from); buf_say(out, " is null, null, cast(row(");
        for (int i = 1; next(&rest, &part); i++) {
            if (i > 1) buf_say(out, ", ");
            Buf at = { 0 };
            snprintf(one, sizeof one, "[%d]", i);
            buf_say(&at, from); buf_say(&at, one); buf_add(&at, "", 1);
            turned(out, at.data, field(part, &name), deep);
            free(at.data);
        }
        buf_say(out, ") as "); spelled(out, k, false); buf_say(out, "))");
        return;
    }
    bool map = begins(k, "map(");
    // The keys are texts so far, and become what they are at the end.
    if (map) { if (!next(&rest, &part)) return; buf_say(out, "cast("); }
    if (!next(&rest, &part)) return;
    buf_say(out, map ? "transform_values(" : "transform(");
    buf_say(out, from);
    if (map) snprintf(one, sizeof one, ", (k%d, v%d) -> ", deep, deep); else snprintf(one, sizeof one, ", v%d -> ", deep);
    buf_say(out, one);
    snprintf(one, sizeof one, "v%d", deep);
    turned(out, one, part, deep + 1);
    buf_say(out, ")");
    if (map) { buf_say(out, " as "); spelled(out, k, false); buf_say(out, ")"); }
}

void trino_from_json(Buf *out, const char *json, const char *type) {
    Kind k = { type, strlen(type) };
    bool more = special(k);
    // A value that is needed several times is written once.
    if (more) buf_say(out, "transform(array[");
    Buf plain = { 0 }, all = { 0 };
    spelled(&plain, k, true);
    spelled(&all, k, false);
    bool same = plain.len == all.len && !memcmp(plain.data, all.data, all.len);
    if (!more && !same) buf_say(out, "cast(");
    buf_say(out, "cast("); buf_say(out, json); buf_say(out, " as "); buf_add(out, plain.data, plain.len); buf_say(out, ")");
    free(plain.data);
    if (more) { buf_say(out, "], v0 -> "); turned(out, "v0", k, 1); buf_say(out, ")[1]"); }
    else if (!same) { buf_say(out, " as "); buf_add(out, all.data, all.len); buf_say(out, ")"); }
    free(all.data);
}

// ---- the names of what stands in a row

typedef struct { Kind name, type; Json value; } Field;

// The fields of a row, or NULL when they cannot be told apart by their names.
static Field *fields(Kind k, int *count) {
    Kind rest = within(k), part;
    Field *all = NULL;
    int n = 0;
    while (next(&rest, &part)) {
        if (n % 16 == 0 && !(all = realloc(all, (size_t)(n + 16) * sizeof *all))) abort();
        all[n].type = field(part, &all[n].name);
        bool fine = all[n].name.n > 0;
        for (int i = 0; fine && i < n; i++) fine = all[i].name.n != all[n].name.n || memcmp(all[i].name.p, all[n].name.p, all[n].name.n) != 0;
        if (!fine) { free(all); return NULL; }
        n++;
    }
    *count = n;
    return all;
}

// The name without the quotes it has in the type.
static void bare(Buf *out, Kind name) {
    bool quoted = *name.p == '"';
    for (size_t i = quoted; i + quoted < name.n; i++) {
        buf_add(out, name.p + i, 1);
        if (quoted && name.p[i] == '"') i++;
    }
}

static void raw(Buf *out, Json v) { buf_add(out, v.p, (size_t)(v.end - v.p)); }

// Goes through a list or a map and hands every value on.
static bool each(Buf *out, Kind k, Json v, bool (*one)(Buf *, Kind, Json, Buf *), Buf *why) {
    bool map = begins(k, "map(");
    Kind rest = within(k), part = { "", 0 };
    if (map) next(&rest, &part);
    next(&rest, &part);
    if (!json_into(&v, map ? '{' : '[')) return true;
    buf_say(out, map ? "{" : "[");
    for (bool first = true; json_more(&v, map ? '}' : ']'); first = false) {
        if (!first) buf_say(out, ",");
        if (map) { raw(out, json_next(&v)); buf_say(out, ":"); }
        if (!one(out, part, json_next(&v), why)) return false;
    }
    buf_say(out, map ? "}" : "]");
    return true;
}

static bool named(Buf *out, Kind k, Json v, Buf *why) {
    k = trimmed(k);
    if (json_kind(v) == (begins(k, "map(") ? '{' : '[') && (begins(k, "map(") || begins(k, "array("))) return each(out, k, v, named, why);
    int n = 0;
    Field *f = begins(k, "row(") && json_kind(v) == '[' ? fields(k, &n) : NULL;
    if (!f) { raw(out, v); return true; }
    json_into(&v, '[');
    buf_say(out, "{");
    for (int i = 0; i < n && json_more(&v, ']'); i++) {
        if (i) buf_say(out, ",");
        Buf name = { 0 };
        bare(&name, f[i].name);
        json_text(out, name.data, name.len);
        free(name.data);
        buf_say(out, ":");
        named(out, f[i].type, json_next(&v), why);
    }
    buf_say(out, "}");
    free(f);
    return true;
}

// The field with this name, or -1.
static int found(const Field *f, int n, Json key) {
    char *said = json_string(key);
    int at = -1;
    for (int i = 0; said && i < n && at < 0; i++) {
        Buf name = { 0 };
        bare(&name, f[i].name);
        if (name.len == strlen(said) && !memcmp(name.data, said, name.len)) at = i;
        free(name.data);
    }
    free(said);
    return at;
}

static bool placed(Buf *out, Kind k, Json v, Buf *why) {
    k = trimmed(k);
    if (json_kind(v) == (begins(k, "map(") ? '{' : '[') && (begins(k, "map(") || begins(k, "array("))) return each(out, k, v, placed, why);
    int n = 0;
    Field *f = begins(k, "row(") && json_kind(v) == '{' ? fields(k, &n) : NULL;
    if (!f) { raw(out, v); return true; }
    for (int i = 0; i < n; i++) f[i].value = (Json){ 0 };
    bool ok = json_into(&v, '{');
    while (ok && json_more(&v, '}')) {
        Json key = json_next(&v), value = json_next(&v);
        int at = found(f, n, key);
        if (at >= 0) { f[at].value = value; continue; }
        buf_say(why, "There is no field "); raw(why, key); buf_say(why, " in "); buf_add(why, k.p, k.n); buf_say(why, ".");
        ok = false;
    }
    buf_say(out, "[");
    for (int i = 0; ok && i < n; i++) {
        if (i) buf_say(out, ",");
        if (f[i].value.p) ok = placed(out, f[i].type, f[i].value, why); else buf_say(out, "null");
    }
    buf_say(out, "]");
    free(f);
    return ok;
}

void trino_named(Buf *out, const char *type, const char *json, size_t n) { named(out, (Kind){ type, strlen(type) }, (Json){ json, json + n }, NULL); }

bool trino_placed(Buf *out, const char *type, const char *json, size_t n, Buf *why) {
    return placed(out, (Kind){ type, strlen(type) }, (Json){ json, json + n }, why);
}
