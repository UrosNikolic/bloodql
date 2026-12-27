// Writes a table the way `convex/schema.ts` has it, so a person can copy it from here.
#include "convex.h"

// Whether a name can stand in TypeScript without quotes.
static bool is_plain(const char *name, size_t len) {
    for (size_t i = 0; i < len; i++) if (!isalpha((unsigned char)name[i]) && name[i] != '_' && !(i && isdigit((unsigned char)name[i]))) return false;
    return len > 0;
}

static void key_of(Buf *out, Json name) {
    size_t n = (size_t)(name.end - name.p);
    if (n > 2 && is_plain(name.p + 1, n - 2)) buf_add(out, name.p + 1, n - 2); else buf_add(out, name.p, n);
}

static void indent(Buf *out, int deep) { for (int i = 0; i < deep; i++) buf_say(out, "  "); }

static void field_text(Buf *out, Json about, int deep) {
    static const char *const names[] = { "fieldType", "optional" };
    Json f[2];
    if (!json_fields(&about, names, f, 2)) { buf_say(out, "v.any()"); return; }
    bool optional = json_kind(f[1]) == 't';
    if (optional) buf_say(out, "v.optional(");
    convex_type_text(out, f[0], deep);
    if (optional) buf_say(out, ")");
}

// The fields between braces, each on a line of its own.
static void object_text(Buf *out, Json fields, int deep) {
    bool any = false;
    buf_say(out, "{");
    if (json_into(&fields, '{')) while (json_more(&fields, '}')) {
        Json name = json_next(&fields), about = json_next(&fields);
        buf_say(out, "\n");
        indent(out, deep + 1);
        key_of(out, name);
        buf_say(out, ": ");
        field_text(out, about, deep + 1);
        buf_say(out, ",");
        any = true;
    }
    if (any) { buf_say(out, "\n"); indent(out, deep); }
    buf_say(out, "}");
}

static void literal_text(Buf *out, Json value) {
    Buf plain = { 0 };
    size_t n = (size_t)(value.end - value.p);
    // Convex writes a whole number as `1.0`, which nobody types.
    if (n > 2 && *value.p != '"' && !memcmp(value.end - 2, ".0", 2)) n -= 2;
    if (json_kind(value) != '{') { buf_add(out, value.p, n); return; }
    // An int64 is written with an n behind it.
    static const char whole[] = "{\"type\":\"bigint\"}";
    convex_plain(&plain, value, (Json){ whole, whole + sizeof whole - 1 });
    buf_add(out, plain.data, plain.len);
    if (convex_kind(value) == IS_WHOLE) buf_say(out, "n");
    free(plain.data);
}

void convex_type_text(Buf *out, Json type, int deep) {
    static const char *const names[] = { "type", "value", "tableName", "keys", "values" };
    static const char *const same[] = { "null", "number", "boolean", "string", "bytes", "any", "commitTs" };
    Json f[5];
    if (!json_fields(&type, names, f, 5)) { buf_say(out, "v.any()"); return; }
    for (size_t i = 0; i < sizeof same / sizeof *same; i++) if (json_is(f[0], same[i])) { convex_say(out, "v.%s()", same[i]); return; }
    if (json_is(f[0], "bigint")) buf_say(out, "v.int64()");
    else if (json_is(f[0], "id") && f[2].p) { buf_say(out, "v.id("); buf_add(out, f[2].p, (size_t)(f[2].end - f[2].p)); buf_say(out, ")"); }
    else if (json_is(f[0], "literal") && f[1].p) { buf_say(out, "v.literal("); literal_text(out, f[1]); buf_say(out, ")"); }
    else if (json_is(f[0], "array")) { buf_say(out, "v.array("); convex_type_text(out, f[1], deep); buf_say(out, ")"); }
    else if (json_is(f[0], "record")) { buf_say(out, "v.record("); convex_type_text(out, f[3], deep); buf_say(out, ", "); convex_type_text(out, json_get(f[4], "fieldType"), deep); buf_say(out, ")"); }
    else if (json_is(f[0], "object")) { buf_say(out, "v.object("); object_text(out, f[1], deep); buf_say(out, ")"); }
    else if (json_is(f[0], "union")) {
        bool first = true;
        buf_say(out, "v.union(");
        if (json_into(&f[1], '[')) for (; json_more(&f[1], ']'); first = false) { if (!first) buf_say(out, ", "); convex_type_text(out, json_next(&f[1]), deep); }
        buf_say(out, ")");
    } else buf_say(out, "v.any()");
}

// What documents without a schema hold, as far as anybody has seen them.
static void seen_text(Buf *out, const Table *t, int deep) {
    static const struct { uint32_t kind; const char *text; } all[] = { { IS_TEXT, "v.string()" }, { IS_REAL, "v.number()" }, { IS_WHOLE, "v.int64()" }, { IS_YES, "v.boolean()" }, { IS_BYTES, "v.bytes()" }, { IS_LIST, "v.array(v.any())" }, { IS_OBJECT, "v.record(v.string(), v.any())" }, { IS_NULL, "v.null()" } };
    buf_say(out, "{");
    for (uint32_t i = 0; i < t->count; i++) {
        const Field *f = &t->fields[i];
        if (*f->name == '_') continue;
        buf_say(out, "\n");
        indent(out, deep + 1);
        if (is_plain(f->name, strlen(f->name))) buf_say(out, f->name); else convex_text(out, f->name);
        buf_say(out, ": ");
        if (f->optional) buf_say(out, "v.optional(");
        bool every = !f->holds || (f->holds & IS_ANY) == IS_ANY, many = !every && (f->holds & (f->holds - 1)), first = true;
        if (every) buf_say(out, "v.any()");
        if (many) buf_say(out, "v.union(");
        for (size_t k = 0; !every && k < sizeof all / sizeof *all; k++) {
            if (!(f->holds & all[k].kind)) continue;
            if (!first) buf_say(out, ", ");
            buf_say(out, all[k].text);
            first = false;
        }
        if (many) buf_say(out, ")");
        if (f->optional) buf_say(out, ")");
        buf_say(out, ",");
    }
    buf_say(out, "\n");
    indent(out, deep);
    buf_say(out, "}");
}

static void names_text(Buf *out, const Index *x, uint32_t from) {
    buf_say(out, "[");
    for (uint32_t i = from; i < x->count; i++) { if (i > from) buf_say(out, ", "); convex_text(out, x->fields[i]); }
    buf_say(out, "]");
}

static void index_text(Buf *out, const Index *x) {
    static const char *const calls[] = { "index", "searchIndex", "vectorIndex" };
    convex_say(out, "\n  .%s(", calls[x->kind]);
    convex_text(out, x->name);
    buf_say(out, ", ");
    if (x->kind == INDEX_PLAIN && !x->staged) { names_text(out, x, 0); buf_say(out, ")"); return; }
    if (x->kind == INDEX_PLAIN) { buf_say(out, "{ fields: "); names_text(out, x, 0); } else {
        convex_say(out, "{ %s: ", x->kind == INDEX_SEARCH ? "searchField" : "vectorField");
        convex_text(out, x->count ? x->fields[0] : "");
        if (x->kind == INDEX_VECTOR) convex_say(out, ", dimensions: %u", x->dimensions);
        if (x->count > 1) { buf_say(out, ", filterFields: "); names_text(out, x, 1); }
    }
    buf_say(out, x->staged ? ", staged: true })" : " })");
}

void convex_script(Buf *out, const Table *t) {
    static const char *const names[] = { "type", "value" };
    Json f[2], at = t->shape;
    if (t->system) return;
    if (is_plain(t->name, strlen(t->name))) buf_say(out, t->name); else convex_text(out, t->name);
    buf_say(out, ": defineTable(");
    if (t->planned && json_fields(&at, names, f, 2)) { if (json_is(f[0], "object")) object_text(out, f[1], 0); else convex_type_text(out, t->shape, 0); } else if (t->planned) buf_say(out, "v.any()"); else seen_text(out, t, 0);
    buf_say(out, ")");
    for (uint32_t i = 0; i < t->index_count; i++) index_text(out, &t->indexes[i]);
    buf_say(out, ",");
}
