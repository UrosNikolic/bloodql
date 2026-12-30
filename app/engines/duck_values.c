// The values of DuckDB, straight out of its memory. A nested one becomes JSON, which every type can be read back from.
#include "duck.h"
#include "read.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static void *room(size_t n, size_t each) {
    void *p = calloc(n ? n : 1, each);
    if (!p) abort();
    return p;
}

static char *kept(char *theirs) {
    char *mine = copy_text(theirs ? theirs : "");
    duckdb_free(theirs);
    return mine;
}

void shape_of(Shape *out, void *type) {
    *out = (Shape){ .id = type ? duckdb_get_type_id(type) : 0 };
    switch (out->id) {
        case DUCK_VARCHAR: {
            char *alias = duckdb_logical_type_get_alias(type);
            out->json = alias && !strcasecmp(alias, "json");
            duckdb_free(alias);
            break;
        }
        case DUCK_DECIMAL:
            out->inner = duckdb_decimal_internal_type(type);
            out->size = duckdb_decimal_width(type);
            out->scale = duckdb_decimal_scale(type);
            break;
        case DUCK_ENUM:
            out->inner = duckdb_enum_internal_type(type);
            out->count = duckdb_enum_dictionary_size(type);
            out->names = room(out->count, sizeof *out->names);
            for (uint32_t i = 0; i < out->count; i++) out->names[i] = kept(duckdb_enum_dictionary_value(type, i));
            break;
        case DUCK_LIST: case DUCK_ARRAY:
            out->parts = room(1, sizeof *out->parts);
            if (out->id == DUCK_ARRAY) out->size = duckdb_array_type_array_size(type);
            shape_of(out->parts, out->id == DUCK_ARRAY ? duckdb_array_type_child_type(type) : duckdb_list_type_child_type(type));
            break;
        case DUCK_MAP:
            out->parts = room(2, sizeof *out->parts);
            shape_of(&out->parts[0], duckdb_map_type_key_type(type));
            shape_of(&out->parts[1], duckdb_map_type_value_type(type));
            break;
        case DUCK_STRUCT: case DUCK_UNION: {
            bool any = out->id == DUCK_UNION;
            out->count = (uint32_t)(any ? duckdb_union_type_member_count(type) : duckdb_struct_type_child_count(type));
            out->parts = room(out->count, sizeof *out->parts);
            out->names = room(out->count, sizeof *out->names);
            for (uint32_t i = 0; i < out->count; i++) {
                out->names[i] = kept(any ? duckdb_union_type_member_name(type, i) : duckdb_struct_type_child_name(type, i));
                shape_of(&out->parts[i], any ? duckdb_union_type_member_type(type, i) : duckdb_struct_type_child_type(type, i));
            }
            break;
        }
        default: break;
    }
    if (type) duckdb_destroy_logical_type(&type);
}

static uint32_t parts_of(const Shape *s) { return s->id == DUCK_LIST || s->id == DUCK_ARRAY ? 1 : s->id == DUCK_MAP ? 2 : s->id == DUCK_ENUM ? 0 : s->count; }

void shape_free(Shape *s) {
    for (uint32_t i = 0; s->parts && i < parts_of(s); i++) shape_free(&s->parts[i]);
    for (uint32_t i = 0; s->names && i < s->count; i++) free(s->names[i]);
    free(s->parts);
    free(s->names);
    *s = (Shape){ 0 };
}

bool shape_foreign(const Shape *s) {
    if (s->id == DUCK_BIGNUM || s->id == DUCK_GEOMETRY || s->id == DUCK_VARIANT || s->id > DUCK_TIMESTAMP_TZ_NS || s->id == DUCK_ANY) return true;
    for (uint32_t i = 0; i < parts_of(s); i++) if (shape_foreign(&s->parts[i])) return true;
    return false;
}

bool shape_number(const Shape *s) { return (s->id >= DUCK_TINYINT && s->id <= DUCK_DOUBLE) || s->id == DUCK_HUGEINT || s->id == DUCK_UHUGEINT || s->id == DUCK_DECIMAL; }

static void name_of_part(const char *name, Buf *out) {
    bool plain = *name && (*name < '0' || *name > '9');
    for (const char *p = name; *p; p++) if (!((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '_')) plain = false;
    if (plain) { buf_say(out, name); return; }
    buf_say(out, "\"");
    for (const char *p = name; *p; p++) { if (*p == '"') buf_say(out, "\""); buf_add(out, p, 1); }
    buf_say(out, "\"");
}

void shape_name(const Shape *s, Buf *out) {
    static const char *const names[] = { "", "boolean", "tinyint", "smallint", "integer", "bigint", "utinyint", "usmallint", "uinteger", "ubigint", "float", "double",
        "timestamp", "date", "time", "interval", "hugeint", "varchar", "blob", "decimal", "timestamp_s", "timestamp_ms", "timestamp_ns", "enum", "list", "struct",
        "map", "uuid", "union", "bit", "time with time zone", "timestamp with time zone", "uhugeint", "array", "", "bignum", "", "", "", "time_ns", "geometry",
        "variant", "timestamptz_ns" };
    char some[48];
    switch (s->id) {
        case DUCK_VARCHAR: buf_say(out, s->json ? "json" : "varchar"); return;
        case DUCK_DECIMAL: snprintf(some, sizeof some, "decimal(%d,%d)", (int)s->size, s->scale); buf_say(out, some); return;
        case DUCK_LIST: shape_name(s->parts, out); buf_say(out, "[]"); return;
        case DUCK_ARRAY: shape_name(s->parts, out); snprintf(some, sizeof some, "[%" PRIu64 "]", s->size); buf_say(out, some); return;
        case DUCK_MAP: buf_say(out, "map("); shape_name(&s->parts[0], out); buf_say(out, ", "); shape_name(&s->parts[1], out); buf_say(out, ")"); return;
        case DUCK_STRUCT: case DUCK_UNION:
            if (!s->count) { buf_say(out, "struct"); return; }
            buf_say(out, s->id == DUCK_UNION ? "union(" : *s->names[0] ? "struct(" : "tuple(");
            for (uint32_t i = 0; i < s->count; i++) {
                if (i) buf_say(out, ", ");
                if (*s->names[i]) { name_of_part(s->names[i], out); buf_say(out, " "); }
                shape_name(&s->parts[i], out);
            }
            buf_say(out, ")");
            return;
        default: buf_say(out, s->id > 0 && s->id < (int)(sizeof names / sizeof *names) ? names[s->id] : "");
    }
}

void shape_look(Shape *s, void *vector) {
    s->data = duckdb_vector_get_data(vector);
    s->valid = duckdb_vector_get_validity(vector);
    switch (s->id) {
        case DUCK_LIST: shape_look(s->parts, duckdb_list_vector_get_child(vector)); break;
        case DUCK_ARRAY: shape_look(s->parts, duckdb_array_vector_get_child(vector)); break;
        case DUCK_MAP: {
            void *pairs = duckdb_list_vector_get_child(vector);
            shape_look(&s->parts[0], duckdb_struct_vector_get_child(pairs, 0));
            shape_look(&s->parts[1], duckdb_struct_vector_get_child(pairs, 1));
            break;
        }
        case DUCK_STRUCT: for (uint32_t i = 0; i < s->count; i++) shape_look(&s->parts[i], duckdb_struct_vector_get_child(vector, i)); break;
        case DUCK_UNION:
            // The first part says which one of the others counts.
            s->data = duckdb_vector_get_data(duckdb_struct_vector_get_child(vector, 0));
            for (uint32_t i = 0; i < s->count; i++) shape_look(&s->parts[i], duckdb_struct_vector_get_child(vector, i + 1));
            break;
        default: break;
    }
}

bool shape_null(const Shape *s, uint64_t row) { return s->id == DUCK_NULL || (s->valid && !(s->valid[row / 64] >> (row % 64) & 1)); }

// ---- numbers

static void digits(Buf *out, unsigned __int128 n, bool below, int scale) {
    char some[64], *p = some + sizeof some;
    int count = 0;
    do {
        if (scale && count == scale) *--p = '.';
        *--p = (char)('0' + (int)(n % 10));
        n /= 10;
        count++;
    } while (n || count < scale);
    // DuckDB leaves this zero out of a decimal(3,3), but JSON has no numbers without it.
    if (scale && count == scale) { *--p = '.'; *--p = '0'; }
    if (below) *--p = '-';
    buf_add(out, p, (size_t)(some + sizeof some - p));
}
static void whole(Buf *out, __int128 n, int scale) { digits(out, n < 0 ? -(unsigned __int128)n : (unsigned __int128)n, n < 0, scale); }

// As few digits as give the same number again, and as DuckDB writes them. From 1e16 on it writes the power.
static void real(Buf *out, double n, bool narrow) {
    char some[48], text[48];
    if (isnan(n)) { buf_say(out, "nan"); return; }
    if (isinf(n)) { buf_say(out, n < 0 ? "-inf" : "inf"); return; }
    int most = narrow ? 5 : 14;
    do snprintf(some, sizeof some, "%.*e", most, n); while (most++ < (narrow ? 8 : 16) && (narrow ? strtof(some, NULL) != (float)n : strtod(some, NULL) != n));
    char *e = strchr(some, 'e'), *last = e;
    int power = atoi(e + 1);
    while (last[-1] == '0') last--;
    if (last[-1] == '.') last--;
    if (power < -4 || power >= 16) { buf_add(out, some, (size_t)(last - some)); buf_say(out, e); return; }
    char *from = some;
    if (*from == '-') { buf_say(out, "-"); from++; }
    // The digits alone, and then the point where it belongs.
    int count = 0;
    for (char *p = from; p < last; p++) if (*p != '.') text[count++] = *p;
    if (power < 0) {
        buf_say(out, "0.");
        for (int i = -1; i > power; i--) buf_say(out, "0");
        buf_add(out, text, (size_t)count);
        return;
    }
    for (int i = 0; i <= power; i++) buf_add(out, i < count ? &text[i] : "0", 1);
    buf_say(out, ".");
    if (count > power + 1) buf_add(out, text + power + 1, (size_t)(count - power - 1)); else buf_say(out, "0");
}

static __int128 huge(DuckHuge h) { return (__int128)(((unsigned __int128)(uint64_t)h.high << 64) | h.low); }

static __int128 stored(int inner, const void *data, uint64_t row) {
    switch (inner) {
        case DUCK_SMALLINT: return ((const int16_t *)data)[row];
        case DUCK_INTEGER: return ((const int32_t *)data)[row];
        case DUCK_BIGINT: return ((const int64_t *)data)[row];
        default: return huge(((const DuckHuge *)data)[row]);
    }
}

// ---- dates and times

static void day_text(Buf *out, int64_t day) {
    // Days since 1970 into a date, counting years from March.
    int64_t z = day + 719468, era = (z >= 0 ? z : z - 146096) / 146097;
    int64_t of_era = z - era * 146097, year = (of_era - of_era / 1460 + of_era / 36524 - of_era / 146096) / 365;
    int64_t of_year = of_era - (365 * year + year / 4 - year / 100), month = (5 * of_year + 2) / 153, date = of_year - (153 * month + 2) / 5 + 1;
    month += month < 10 ? 3 : -9;
    year += era * 400 + (month <= 2);
    char some[48];
    snprintf(some, sizeof some, "%04lld-%02d-%02d%s", (long long)(year <= 0 ? 1 - year : year), (int)month, (int)date, year <= 0 ? " (BC)" : "");
    buf_say(out, some);
}

// `per` is how many of the units make a second, and what is behind the point ends with the last digit that is not zero.
static void clock_text(Buf *out, int64_t n, int64_t per) {
    char some[48];
    int64_t seconds = n / per, rest = n % per;
    int at = snprintf(some, sizeof some, "%02lld:%02d:%02d", (long long)(seconds / 3600), (int)(seconds / 60 % 60), (int)(seconds % 60));
    if (rest) {
        int wide = per == 1000000000 ? 9 : per == 1000000 ? 6 : 3;
        at += snprintf(some + at, sizeof some - (size_t)at, ".%0*lld", wide, (long long)rest);
        while (some[at - 1] == '0') at--;
    }
    buf_add(out, some, (size_t)at);
}

static void zone_text(Buf *out, int32_t offset) {
    char some[24];
    int32_t n = offset < 0 ? -offset : offset;
    int at = snprintf(some, sizeof some, "%c%02d", offset < 0 ? '-' : '+', n / 3600);
    if (n % 3600) at += snprintf(some + at, sizeof some - (size_t)at, ":%02d", n / 60 % 60);
    if (n % 60) snprintf(some + at, sizeof some - (size_t)at, ":%02d", n % 60);
    buf_say(out, some);
}

static void moment(Buf *out, int64_t n, int64_t per, bool zoned, bool here) {
    if (n == INT64_MAX) { buf_say(out, "infinity"); return; }
    if (n == -INT64_MAX) { buf_say(out, "-infinity"); return; }
    int64_t seconds = n / per, rest = n % per;
    if (rest < 0) { rest += per; seconds--; }
    int32_t offset = 0;
    if (zoned && here) {
        time_t t = (time_t)seconds;
        struct tm parts;
        if (localtime_r(&t, &parts)) offset = (int32_t)parts.tm_gmtoff;
        seconds += offset;
    }
    int64_t day = seconds / 86400, of_day = seconds % 86400;
    if (of_day < 0) { of_day += 86400; day--; }
    day_text(out, day);
    buf_say(out, " ");
    clock_text(out, of_day * per + rest, per);
    if (zoned) zone_text(out, offset);
}

static void span(Buf *out, DuckSpan s) {
    char some[64];
    const char *between = "";
    const struct { int32_t n; const char *one; } list[] = { { s.months / 12, "year" }, { s.months % 12, "month" }, { s.days, "day" } };
    for (size_t i = 0; i < 3; i++) {
        if (!list[i].n) continue;
        snprintf(some, sizeof some, "%s%d %s%s", between, list[i].n, list[i].one, list[i].n == 1 || list[i].n == -1 ? "" : "s");
        buf_say(out, some);
        between = " ";
    }
    if (!s.micros && *between) return;
    buf_say(out, between);
    if (s.micros < 0) buf_say(out, "-");
    // The smallest number has no opposite, and nothing is lost by one millionth of a second after 292 thousand years.
    clock_text(out, s.micros == INT64_MIN ? INT64_MAX : llabs(s.micros), 1000000);
}

// ---- texts and bytes

static const char *text_at(const void *data, uint64_t row, uint32_t *n) {
    const DuckText *t = (const DuckText *)data + row;
    *n = t->small.length;
    return *n <= 12 ? t->small.inlined : t->large.at;
}

static void bytes(Buf *out, const char *p, uint32_t n) {
    buf_room(out, (size_t)n * 2 + 2);
    memcpy(out->data + out->len, "\\x", 2);
    hex_of(out->data + out->len + 2, p, n);
    out->len += (size_t)n * 2 + 2;
}

// The first byte says how many bits at the start of the second one do not count.
static void bits(Buf *out, const char *p, uint32_t n) {
    if (n < 2) return;
    uint32_t skip = (uint8_t)p[0];
    buf_room(out, ((size_t)n - 1) * 8);
    for (uint64_t i = skip; i < ((uint64_t)n - 1) * 8; i++) out->data[out->len++] = (char)('0' + ((uint8_t)p[1 + i / 8] >> (7 - i % 8) & 1));
}

static void uuid(Buf *out, DuckHuge h) {
    // Its highest bit is turned around, so that they sort as numbers.
    uint64_t high = (uint64_t)h.high ^ (1ull << 63);
    char some[40];
    snprintf(some, sizeof some, "%08x-%04x-%04x-%04x-%012" PRIx64, (uint32_t)(high >> 32), (uint32_t)(high >> 16 & 0xffff), (uint32_t)(high & 0xffff), (uint32_t)(h.low >> 48), (uint64_t)(h.low & 0xffffffffffffull));
    buf_say(out, some);
}

// ---- everything together

static void as_json(const Shape *s, uint64_t row, bool here, Buf *out);

static void list_text(const Shape *s, uint64_t from, uint64_t n, bool here, Buf *out) {
    buf_say(out, "[");
    for (uint64_t i = 0; i < n; i++) {
        if (i) buf_say(out, ", ");
        as_json(s, from + i, here, out);
    }
    buf_say(out, "]");
}

void shape_text(const Shape *s, uint64_t row, bool here, Buf *out) {
    const void *d = s->data;
    uint32_t n;
    switch (s->id) {
        case DUCK_BOOLEAN: buf_say(out, ((const uint8_t *)d)[row] ? "true" : "false"); break;
        case DUCK_TINYINT: whole(out, ((const int8_t *)d)[row], 0); break;
        case DUCK_SMALLINT: whole(out, ((const int16_t *)d)[row], 0); break;
        case DUCK_INTEGER: whole(out, ((const int32_t *)d)[row], 0); break;
        case DUCK_BIGINT: whole(out, ((const int64_t *)d)[row], 0); break;
        case DUCK_UTINYINT: whole(out, ((const uint8_t *)d)[row], 0); break;
        case DUCK_USMALLINT: whole(out, ((const uint16_t *)d)[row], 0); break;
        case DUCK_UINTEGER: whole(out, ((const uint32_t *)d)[row], 0); break;
        case DUCK_UBIGINT: whole(out, ((const uint64_t *)d)[row], 0); break;
        case DUCK_HUGEINT: whole(out, huge(((const DuckHuge *)d)[row]), 0); break;
        case DUCK_UHUGEINT: digits(out, (unsigned __int128)huge(((const DuckHuge *)d)[row]), false, 0); break;
        case DUCK_DECIMAL: whole(out, stored(s->inner, d, row), s->scale); break;
        case DUCK_FLOAT: real(out, ((const float *)d)[row], true); break;
        case DUCK_DOUBLE: real(out, ((const double *)d)[row], false); break;
        case DUCK_DATE: {
            int32_t day = ((const int32_t *)d)[row];
            if (day == INT32_MAX || day == -INT32_MAX) buf_say(out, day < 0 ? "-infinity" : "infinity");
            else day_text(out, day);
            break;
        }
        case DUCK_TIME: clock_text(out, ((const int64_t *)d)[row], 1000000); break;
        case DUCK_TIME_NS: clock_text(out, ((const int64_t *)d)[row], 1000000000); break;
        case DUCK_TIME_TZ: {
            uint64_t both = ((const uint64_t *)d)[row];
            clock_text(out, (int64_t)(both >> 24), 1000000);
            zone_text(out, 16 * 3600 - 1 - (int32_t)(both & 0xffffff));
            break;
        }
        case DUCK_TIMESTAMP: moment(out, ((const int64_t *)d)[row], 1000000, false, here); break;
        case DUCK_TIMESTAMP_S: moment(out, ((const int64_t *)d)[row], 1, false, here); break;
        case DUCK_TIMESTAMP_MS: moment(out, ((const int64_t *)d)[row], 1000, false, here); break;
        case DUCK_TIMESTAMP_NS: moment(out, ((const int64_t *)d)[row], 1000000000, false, here); break;
        case DUCK_TIMESTAMP_TZ: moment(out, ((const int64_t *)d)[row], 1000000, true, here); break;
        case DUCK_TIMESTAMP_TZ_NS: moment(out, ((const int64_t *)d)[row], 1000000000, true, here); break;
        case DUCK_INTERVAL: span(out, ((const DuckSpan *)d)[row]); break;
        case DUCK_UUID: uuid(out, ((const DuckHuge *)d)[row]); break;
        case DUCK_VARCHAR: { const char *p = text_at(d, row, &n); buf_add(out, p, n); break; }
        case DUCK_BLOB: { const char *p = text_at(d, row, &n); bytes(out, p, n); break; }
        case DUCK_BIT: { const char *p = text_at(d, row, &n); bits(out, p, n); break; }
        case DUCK_ENUM: {
            uint32_t i = s->inner == DUCK_UTINYINT ? ((const uint8_t *)d)[row] : s->inner == DUCK_USMALLINT ? ((const uint16_t *)d)[row] : ((const uint32_t *)d)[row];
            if (i < s->count) buf_say(out, s->names[i]);
            break;
        }
        case DUCK_LIST: { DuckList l = ((const DuckList *)d)[row]; list_text(s->parts, l.offset, l.length, here, out); break; }
        case DUCK_ARRAY: list_text(s->parts, row * s->size, s->size, here, out); break;
        case DUCK_MAP: {
            DuckList l = ((const DuckList *)d)[row];
            Buf key = { 0 };
            buf_say(out, "{");
            for (uint64_t i = 0; i < l.length; i++) {
                key.len = 0;
                shape_text(&s->parts[0], l.offset + i, here, &key);
                if (i) buf_say(out, ", ");
                json_text(out, key.data ? key.data : "", key.len);
                buf_say(out, ": ");
                as_json(&s->parts[1], l.offset + i, here, out);
            }
            buf_say(out, "}");
            free(key.data);
            break;
        }
        case DUCK_STRUCT: {
            // One without names is a tuple, which is a list in JSON.
            bool tuple = s->count && !*s->names[0];
            buf_say(out, tuple ? "[" : "{");
            for (uint32_t i = 0; i < s->count; i++) {
                if (i) buf_say(out, ", ");
                if (!tuple) { json_text(out, s->names[i], strlen(s->names[i])); buf_say(out, ": "); }
                as_json(&s->parts[i], row, here, out);
            }
            buf_say(out, tuple ? "]" : "}");
            break;
        }
        case DUCK_UNION: {
            uint8_t which = ((const uint8_t *)d)[row];
            if (which >= s->count) break;
            buf_say(out, "{");
            json_text(out, s->names[which], strlen(s->names[which]));
            buf_say(out, ": ");
            as_json(&s->parts[which], row, here, out);
            buf_say(out, "}");
            break;
        }
        default: break;
    }
}

static bool json_of_its_own(const Shape *s) { return s->json || s->id == DUCK_BOOLEAN || s->id == DUCK_LIST || s->id == DUCK_ARRAY || s->id == DUCK_MAP || s->id == DUCK_STRUCT || s->id == DUCK_UNION; }

static void as_json(const Shape *s, uint64_t row, bool here, Buf *out) {
    if (shape_null(s, row)) { buf_say(out, "null"); return; }
    size_t from = out->len;
    if (json_of_its_own(s)) { shape_text(s, row, here, out); return; }
    if (shape_number(s)) {
        shape_text(s, row, here, out);
        // JSON has no word for these.
        char last = out->data[out->len - 1];
        if (last != 'n' && last != 'f') return;
        out->len = from;
    }
    Buf text = { 0 };
    if (s->id == DUCK_BLOB) {
        // Inside a list DuckDB reads bytes the way it writes them, each with a sign in front.
        uint32_t n;
        const char *p = text_at(s->data, row, &n);
        buf_room(&text, (size_t)n * 4);
        for (uint32_t i = 0; i < n; i++, text.len += 4) { memcpy(text.data + text.len, "\\x", 2); hex_of(text.data + text.len + 2, p + i, 1); }
    } else shape_text(s, row, here, &text);
    json_text(out, text.data ? text.data : "", text.len);
    free(text.data);
}
