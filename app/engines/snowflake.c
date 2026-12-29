// Snowflake over its SQL API. A statement goes in one request, and the rows that do not fit come back in parts, each asked for by its handle.
#include "pack.h"
#include "reading.h"
#include "service.h"
#include "snowflake.h"
#include "walk.h"

#include <ctype.h>
#include <openssl/crypto.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static const About snowflake_about = { "Snowflake", "Snowflake", NULL, 256, "Add a LIMIT to narrow the result." };

typedef struct {
    Service service;
    // The headers, with who we are in them. They never leave for another host.
    char *head;
    // What every statement runs with. `use` changes these here, so nothing is sent for it.
    char *database, *schema, *warehouse, *role;
    // The session target before warehouse and role were taken out of it, put back when the connection closes.
    char *origin;
    // Where a running statement waits, and its handle, so a stop can end it there.
    char status[1024], handle[128];
} Snowflake;

static void swap_text(char **into, const char *value) {
    char *fresh = copy_text(value);
    free(*into);
    *into = fresh;
}

static void drop(Snowflake *t) {
    if (t->head) OPENSSL_cleanse(t->head, strlen(t->head));
    free(t->head);
    free(t->database);
    free(t->schema);
    free(t->warehouse);
    free(t->role);
    free(t->origin);
    free(t);
}

static void restore_target(Session *s, Snowflake *t) {
    char *origin = t->origin;
    t->origin = NULL;
    if (!origin) return;
    free(s->target);
    s->target = origin;
}

// ---- who we are

// Snowflake takes a bearer token for OAuth, key-pair JWTs and programmatic access tokens alike.
static bool introduce(Session *s, Snowflake *t, Result *r) {
    if (!*s->password)
        return service_fail(r, BQL_LOST, "token", "This Snowflake account wants to know who you are. Enter a token in the connection settings.");
    if (!t->service.address.tls && !web_here(t->service.address.host))
        return service_fail(r, BQL_LOST, "", "Snowflake takes a token only over an encrypted connection. Turn encryption on.");
    if (!service_key(s, &t->service, "a token", r)) return false;
    Buf b = { 0 };
    buf_say(&b, "Authorization: Bearer ");
    buf_say(&b, s->password);
    buf_say(&b, "\r\nAccept: application/json\r\n");
    buf_add(&b, "", 1);
    t->head = b.data;
    return true;
}

// ---- asking

static bool fetch(Session *s, Snowflake *t, const char *path, const char *body, bool read, bool force, bool take429, Buf *reply, Result *r) {
    Service *v = &t->service;
    bool ok = false;
    for (int go = 1;; go++) {
        reply->len = 0;
        v->address.path = path;
        v->address.path_len = strlen(path);
        ok = service_ask(s, v, t->head, body, read || !body, force, reply, r);
        if (!ok) break;
        int code = v->web.code;
        bool busy = code == 502 || code == 503 || code == 504 || (take429 && code == 429);
        // A change either arrived or did not, so only a refusal for being busy is asked again.
        if (!busy || force || go == 20 || (!read && code != 429)) break;
        int wait = v->web.wait ? (int)(v->web.wait < 30 ? v->web.wait : 30) * 1000 : go * 100;
        for (; wait > 0 && !service_stopped(s); wait -= 50) poll(NULL, 0, wait < 50 ? wait : 50);
        if (service_stopped(s)) { ok = service_fail(r, BQL_CANCELLED, "", "Stopped."); break; }
    }
    if (!ok) return false;
    buf_add(reply, "", 1);
    reply->len--;
    return true;
}

static bool wait_ms(Session *s, int ms) {
    for (; ms > 0 && !service_stopped(s); ms -= 50) poll(NULL, 0, ms < 50 ? ms : 50);
    return !service_stopped(s);
}

// ---- what a response says

enum { TOP_META, TOP_DATA, TOP_CODE, TOP_HANDLE, TOP_STATUS, TOP_SQLSTATE, TOP_MESSAGE, TOP_FIELDS };
static const char *const top_names[] = { "resultSetMetaData", "data", "code", "statementHandle", "statementStatusUrl", "sqlState", "message" };
enum { ERR_CODE, ERR_MESSAGE, ERR_SQLSTATE, ERR_HANDLE, ERR_STATUS, ERR_FIELDS };
static const char *const err_names[] = { "code", "message", "sqlState", "statementHandle", "statementStatusUrl" };
enum { META_ROWS, META_FORMAT, META_ROWTYPE, META_PARTITION, META_FIELDS };
static const char *const meta_names[] = { "numRows", "format", "rowType", "partitionInfo" };
enum { COL_NAME, COL_TYPE, COL_FIELDS };
static const char *const col_names[] = { "name", "type" };

static bool unknown(Result *r) {
    return service_fail(r, BQL_LOST, "", "The server did not answer the way Snowflake does. Check the account address.");
}

static void place_in(const char *message, const char *sql, Result *r) {
    unsigned long line = 0, column = 0;
    const char *at = strstr(message, "error line ");
    if (!at || !sql) return;
    if (sscanf(at, "error line %lu at position %lu", &line, &column) != 2 || !line || !column) return;
    uint32_t letters = 1;
    const char *p = sql;
    for (unsigned long n = 1; n < line && *p; p++) { n += *p == '\n'; letters += ((unsigned char)*p & 0xc0) != 0x80; }
    // Snowflake counts from 0 in the line; a place shown to a person counts from 1.
    letters += (uint32_t)column;
    r->position = letters;
}

// A status that is not 200. Reads the error the server gives, or says it told us nothing useful.
static bool refused(Session *s, const Buf *reply, int code, const char *sql, Result *r) {
    if (code == 401) {
        if (!*s->password) return service_fail(r, BQL_LOST, "token", "This Snowflake account wants to know who you are. Enter a token in the connection settings.");
        return service_fail(r, BQL_LOST, "28P01", "Snowflake refused the token.");
    }
    if (code == 403) return service_fail(r, BQL_LOST, "", "Snowflake does not let this user in.");
    if (code == 404) return unknown(r);
    if (code == 408) return service_fail(r, BQL_ERROR, "", "Snowflake gave up on the statement.");
    Json all = { reply->data, reply->data + reply->len }, f[ERR_FIELDS];
    bool shape = reply->len && json_fields(&all, err_names, f, ERR_FIELDS);
    if (shape) { json_skip(&all); if (all.p != all.end) shape = false; }
    char *e_code = shape ? json_string(f[ERR_CODE]) : NULL;
    char *message = shape ? json_string(f[ERR_MESSAGE]) : NULL;
    char *sqlstate = shape ? json_string(f[ERR_SQLSTATE]) : NULL;
    if (!message) {
        free(e_code);
        free(sqlstate);
        if (code == 422 || code == 400) return unknown(r);
        char why[80];
        snprintf(why, sizeof why, "The server answered with status %d.", code);
        return service_fail(r, BQL_ERROR, "", why);
    }
    bool stopped = (sqlstate && !strcmp(sqlstate, "57014")) || (e_code && !strcmp(e_code, "000604"))
        || strcasestr(message, "canceled") || strcasestr(message, "cancelled");
    if (stopped) service_fail(r, BQL_CANCELLED, e_code ? e_code : "", message);
    else {
        service_fail(r, BQL_ERROR, e_code ? e_code : "", message);
        place_in(message, sql, r);
    }
    free(e_code);
    free(message);
    free(sqlstate);
    return false;
}

// Paths the server gave as text go into the request line, so they must not carry spaces or line ends.
static bool clean_path(const char *raw, char *out, size_t room) {
    const char *p = raw, *scheme = strstr(raw, "://");
    if (scheme) { p = strchr(scheme + 3, '/'); if (!p) return false; }
    size_t n = strlen(p);
    if (!n || n >= room) return false;
    for (size_t i = 0; i < n; i++) if ((unsigned char)p[i] <= 32 || (unsigned char)p[i] == 127) return false;
    memcpy(out, p, n + 1);
    return true;
}

static bool set_target(Snowflake *t, Json handle, Json status) {
    char *h = json_string(handle), *s = json_string(status);
    bool ok = false;
    if (h && *h && strlen(h) < sizeof t->handle) {
        bool safe = true;
        for (const char *p = h; *p; p++) if ((unsigned char)*p <= 32 || (unsigned char)*p == 127 || *p == '/' || *p == '?' || *p == '#') { safe = false; break; }
        if (safe) { snprintf(t->handle, sizeof t->handle, "%s", h); ok = true; }
    }
    if (s && *s) {
        static const char api[] = "/api/v2/statements/";
        char path[sizeof t->status];
        if (clean_path(s, path, sizeof path) && !strncmp(path, api, sizeof api - 1)) { snprintf(t->status, sizeof t->status, "%s", path); ok = true; }
    }
    if (!t->status[0] && t->handle[0]) {
        int n = snprintf(t->status, sizeof t->status, "/api/v2/statements/%s", t->handle);
        if (n > 0 && (size_t)n < sizeof t->status) ok = true;
    }
    free(h);
    free(s);
    return ok;
}

static bool base_path(const Snowflake *t, char *out, size_t room) {
    if (t->status[0]) {
        size_t n = strcspn(t->status, "?");
        if (n && n < room) { memcpy(out, t->status, n); out[n] = 0; return true; }
    }
    if (t->handle[0]) {
        int n = snprintf(out, room, "/api/v2/statements/%s", t->handle);
        return n > 0 && (size_t)n < room;
    }
    return false;
}

// Tells Snowflake that nobody waits for the answer any more.
static void cancel_run(Session *s, Snowflake *t) {
    char base[sizeof t->status], path[sizeof t->status + 16];
    if (!base_path(t, base, sizeof base) || snprintf(path, sizeof path, "%s/cancel", base) >= (int)sizeof path) return;
    t->service.web.method = "POST ";
    Buf none = { 0 };
    Result *said = result_new();
    fetch(s, t, path, "", true, true, false, &none, said);
    result_drop(said);
    free(none.data);
    t->service.web.method = NULL;
}

static bool poll_status(Session *s, Snowflake *t, const char *sql, Result *r, Buf *reply) {
    int wait = 100;
    for (;;) {
        if (!wait_ms(s, wait)) { cancel_run(s, t); return service_fail(r, BQL_CANCELLED, "", "Stopped."); }
        if (!t->status[0]) return unknown(r);
        if (!fetch(s, t, t->status, NULL, true, false, false, reply, r)) {
            if (r->status == BQL_CANCELLED) cancel_run(s, t);
            return false;
        }
        int code = t->service.web.code;
        if (code == 200) return true;
        if (code == 202 || code == 429) { wait = wait < 1000 ? wait * 2 : 1000; continue; }
        return refused(s, reply, code, sql, r);
    }
}

// ---- reading an answer

static uint32_t count_list(Json list) {
    uint32_t n = 0;
    Json it = list;
    if (!json_into(&it, '[')) return 0;
    while (json_more(&it, ']')) { if (!json_next(&it).p) break; n++; }
    return n;
}

static char *wire_type(const char *type) {
    static const struct { const char *from, *to; } kinds[] = {
        { "FIXED", "number" }, { "REAL", "float" }, { "DECFLOAT", "float" }, { "TEXT", "varchar" },
        { "BINARY", "binary" }, { "BOOLEAN", "boolean" }, { "DATE", "date" }, { "TIME", "time" },
        { "TIMESTAMP_LTZ", "timestamp_ltz" }, { "TIMESTAMP_NTZ", "timestamp_ntz" }, { "TIMESTAMP_TZ", "timestamp_tz" },
        { "VARIANT", "variant" }, { "OBJECT", "object" }, { "ARRAY", "array" },
        { "GEOGRAPHY", "geography" }, { "GEOMETRY", "geometry" },
    };
    for (size_t i = 0; i < sizeof kinds / sizeof *kinds; i++)
        if (!strcasecmp(type, kinds[i].from)) return copy_text(kinds[i].to);
    Buf b = { 0 };
    for (const char *p = type; *p; p++) { char c = (char)tolower((unsigned char)*p); buf_add(&b, &c, 1); }
    buf_add(&b, "", 1);
    return b.data;
}

static bool is_dml_name(const char *name) {
    return name && (!strcasecmp(name, "number of rows inserted") || !strcasecmp(name, "number of rows updated") || !strcasecmp(name, "number of rows deleted"));
}

static bool columns_from(Result *r, Json rowType, bool *dml) {
    uint32_t n = count_list(rowType);
    *dml = false;
    if (!n) return true;
    if (n == 1) {
        Json it = rowType;
        if (json_into(&it, '[') && json_more(&it, ']')) {
            Json one = json_next(&it), f[COL_FIELDS];
            if (json_fields(&one, col_names, f, COL_FIELDS)) {
                char *name = json_string(f[COL_NAME]);
                if (is_dml_name(name)) { *dml = true; free(name); return true; }
                free(name);
            }
        }
    }
    result_columns(r, n);
    Json it = rowType;
    json_into(&it, '[');
    for (uint32_t i = 0; i < n && json_more(&it, ']'); i++) {
        Json one = json_next(&it), f[COL_FIELDS];
        if (!json_fields(&one, col_names, f, COL_FIELDS)) return false;
        char *name = json_string(f[COL_NAME]), *raw = json_string(f[COL_TYPE]);
        r->names[i] = name ? name : copy_text("");
        r->types[i] = raw ? wire_type(raw) : copy_text("");
        free(raw);
    }
    return true;
}

// A value written as digits or letters goes back the way it came, or as plain text when the server chose that.
static uint64_t cell_uint(Json v) {
    char kind = json_kind(v);
    if (!kind || kind == 'n') return 0;
    if (kind != '"') {
        char buf[32];
        size_t n = (size_t)(v.end - v.p);
        if (n >= sizeof buf) n = sizeof buf - 1;
        memcpy(buf, v.p, n);
        buf[n] = 0;
        return strtoull(buf, NULL, 10);
    }
    Buf plain = { 0 };
    json_plain(&plain, v.p + 1, (size_t)(v.end - v.p) - 2);
    buf_add(&plain, "", 1);
    uint64_t n = plain.data ? strtoull(plain.data, NULL, 10) : 0;
    free(plain.data);
    return n;
}

static uint64_t dml_count(Json data) {
    Json it = data, row;
    if (!json_into(&it, '[') || !json_more(&it, ']')) return 0;
    row = json_next(&it);
    if (!json_into(&row, '[') || !json_more(&row, ']')) return 0;
    return cell_uint(json_next(&row));
}

static bool signed_text(const char *p, size_t n, int64_t *out) {
    size_t i = 0;
    bool negative = false;
    if (i < n && (p[i] == '-' || p[i] == '+')) { negative = p[i] == '-'; i++; }
    if (i == n) return false;
    uint64_t v = 0;
    for (; i < n; i++) {
        if (!isdigit((unsigned char)p[i])) return false;
        int d = p[i] - '0';
        if (v > ((uint64_t)INT64_MAX - (uint64_t)d) / 10) return false;
        v = v * 10 + (uint64_t)d;
    }
    *out = negative ? -(int64_t)v : (int64_t)v;
    return true;
}

static void date_into(int64_t days, Buf *out) {
    int64_t z = days + 719468;
    int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    int64_t doe = z - era * 146097;
    int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int64_t y = yoe + era * 400;
    int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    int64_t mp = (5 * doy + 2) / 153;
    int64_t d = doy - (153 * mp + 2) / 5 + 1;
    int64_t m = mp + (mp < 10 ? 3 : -9);
    y += m <= 2;
    char buf[48];
    snprintf(buf, sizeof buf, "%04lld-%02lld-%02lld", (long long)y, (long long)m, (long long)d);
    buf_say(out, buf);
}

static void append_frac(Buf *out, const char *frac, size_t n) {
    while (n && frac[n - 1] == '0') n--;
    if (!n) return;
    buf_add(out, ".", 1);
    buf_add(out, frac, n);
}

static void stamp_into(int64_t sec, const char *frac, size_t fn, Buf *out) {
    int64_t days = sec / 86400, rem = sec % 86400;
    if (rem < 0) { rem += 86400; days--; }
    date_into(days, out);
    char buf[48];
    snprintf(buf, sizeof buf, " %02lld:%02lld:%02lld", (long long)(rem / 3600), (long long)((rem % 3600) / 60), (long long)(rem % 60));
    buf_say(out, buf);
    if (frac) append_frac(out, frac, fn);
}

// A decimal count of seconds, with the fraction kept as the server wrote it.
static bool epoch_parts(const char *p, size_t n, int64_t *sec, char *frac, size_t room, size_t *fused) {
    size_t i = 0;
    bool negative = false;
    if (i < n && (p[i] == '-' || p[i] == '+')) { negative = p[i] == '-'; i++; }
    size_t from = i;
    uint64_t whole = 0;
    while (i < n && isdigit((unsigned char)p[i])) {
        int d = p[i] - '0';
        if (whole > (UINT64_MAX - (uint64_t)d) / 10) return false;
        whole = whole * 10 + (uint64_t)d;
        i++;
    }
    if (i == from) return false;
    *fused = 0;
    if (i < n) {
        if (p[i] != '.') return false;
        size_t start = ++i;
        while (i < n && isdigit((unsigned char)p[i])) i++;
        if (i == start || i != n) return false;
        size_t k = i - start;
        if (k >= room) k = room - 1;
        memcpy(frac, p + start, k);
        frac[k] = 0;
        *fused = k;
    }
    if (whole > (uint64_t)INT64_MAX) return false;
    int64_t value = (int64_t)whole;
    if (!negative) { *sec = value; return true; }
    bool nz = false;
    for (size_t k = 0; k < *fused; k++) if (frac[k] != '0') nz = true;
    if (!nz) { *sec = -value; return true; }
    // The floor of a negative time, and the fraction above it.
    *sec = -value - 1;
    int carry = 1;
    for (size_t k = *fused; k > 0; k--) {
        int d = (9 - (frac[k - 1] - '0')) + carry;
        if (d >= 10) { d -= 10; carry = 1; } else carry = 0;
        frac[k - 1] = (char)('0' + d);
    }
    return true;
}

static bool time_into(const char *p, size_t n, Buf *out) {
    size_t i = 0;
    uint64_t sec = 0;
    bool digits = false;
    while (i < n && isdigit((unsigned char)p[i])) {
        if (sec > 1000000000000ULL) return false;
        sec = sec * 10 + (uint64_t)(p[i] - '0');
        i++;
        digits = true;
    }
    if (!digits || sec >= 86400) return false;
    const char *frac = NULL;
    size_t fn = 0;
    if (i < n) {
        if (p[i] != '.' || i + 1 == n) return false;
        frac = p + i + 1;
        fn = n - i - 1;
        for (size_t k = 0; k < fn; k++) if (!isdigit((unsigned char)frac[k])) return false;
    }
    char buf[80];
    snprintf(buf, sizeof buf, "%02llu:%02llu:%02llu", (unsigned long long)(sec / 3600), (unsigned long long)((sec % 3600) / 60), (unsigned long long)(sec % 60));
    buf_say(out, buf);
    if (frac) append_frac(out, frac, fn);
    return true;
}

static bool stamp_tz_into(const char *p, size_t n, Buf *out) {
    const char *space = memchr(p, ' ', n);
    if (!space) space = memchr(p, '\t', n);
    if (!space) return false;
    int64_t sec, raw_off;
    char frac[64];
    size_t fn = 0;
    if (!epoch_parts(p, (size_t)(space - p), &sec, frac, sizeof frac, &fn)) return false;
    const char *q = space + 1;
    size_t qn = n - (size_t)(q - p);
    while (qn && isspace((unsigned char)*q)) { q++; qn--; }
    if (!signed_text(q, qn, &raw_off) || raw_off < 720 || raw_off > 2160) return false;
    int64_t minutes = raw_off - 1440;
    stamp_into(sec + minutes * 60, fn ? frac : NULL, fn, out);
    char zone[32];
    char sign = minutes < 0 ? '-' : '+';
    int64_t abs = minutes < 0 ? -minutes : minutes;
    snprintf(zone, sizeof zone, " %c%02lld:%02lld", sign, (long long)(abs / 60), (long long)(abs % 60));
    buf_say(out, zone);
    return true;
}

static void put(Result *r, const char *type, Json v) {
    char kind = json_kind(v);
    if (!kind || kind == 'n') { result_value(r, "", 0, true); return; }
    if (kind != '"') { result_value(r, v.p, (size_t)(v.end - v.p), false); return; }
    Buf raw = { 0 }, out = { 0 };
    json_plain(&raw, v.p + 1, (size_t)(v.end - v.p) - 2);
    const char *p = raw.data ? raw.data : "";
    size_t n = raw.len;
    bool converted = false;
    if (!strcmp(type, "binary")) {
        buf_say(&out, "\\x");
        for (size_t i = 0; i < n; i++) {
            char c = p[i];
            if (c >= 'A' && c <= 'F') c = (char)(c - 'A' + 'a');
            buf_add(&out, &c, 1);
        }
        converted = true;
    } else if (!strcmp(type, "date")) {
        int64_t days;
        if (signed_text(p, n, &days)) { date_into(days, &out); converted = true; }
    } else if (!strcmp(type, "time")) {
        converted = time_into(p, n, &out);
    } else if (!strcmp(type, "timestamp_ntz") || !strcmp(type, "timestamp_ltz")) {
        int64_t sec;
        char frac[64];
        size_t fn = 0;
        if (epoch_parts(p, n, &sec, frac, sizeof frac, &fn)) { stamp_into(sec, fn ? frac : NULL, fn, &out); converted = true; }
    } else if (!strcmp(type, "timestamp_tz")) {
        converted = stamp_tz_into(p, n, &out);
    }
    if (converted) result_value(r, out.data ? out.data : "", out.len, false);
    else result_value(r, p, n, false);
    free(out.data);
    free(raw.data);
}

static bool parse_rows(Result *r, Json data, uint64_t max_rows) {
    if (!json_kind(data) || json_kind(data) == 'n') return true;
    if (!json_into(&data, '[')) return false;
    while (json_more(&data, ']')) {
        if (max_rows && r->rows >= max_rows) { r->truncated = true; return true; }
        Json row = json_next(&data);
        if (!json_into(&row, '[')) return false;
        for (uint32_t i = 0; i < r->columns; i++) {
            Json v = json_more(&row, ']') ? json_next(&row) : (Json){ 0 };
            put(r, r->types[i], v);
        }
        if (r->truncated) return true;
    }
    return true;
}

static bool read_answer(Session *s, Snowflake *t, Request *q, const char *sql, const Buf *reply, Result *r) {
    Json all = { reply->data, reply->data + reply->len }, f[TOP_FIELDS];
    if (!reply->len || !json_fields(&all, top_names, f, TOP_FIELDS)) return unknown(r);
    json_skip(&all);
    if (all.p != all.end) return unknown(r);
    set_target(t, f[TOP_HANDLE], f[TOP_STATUS]);
    uint32_t partitions = 1;
    bool dml = false;
    char meta_kind = json_kind(f[TOP_META]);
    if (meta_kind == '{') {
        Json m = f[TOP_META], mf[META_FIELDS];
        if (!json_fields(&m, meta_names, mf, META_FIELDS)) return unknown(r);
        if (!columns_from(r, mf[META_ROWTYPE], &dml)) return unknown(r);
        partitions = count_list(mf[META_PARTITION]);
        if (!partitions) partitions = 1;
    } else if (meta_kind && meta_kind != 'n') return unknown(r);
    if (dml) { r->affected = dml_count(f[TOP_DATA]); return true; }
    if (!parse_rows(r, f[TOP_DATA], q->max_rows)) return unknown(r);
    for (uint32_t n = 1; n < partitions && !r->truncated; n++) {
        if (q->max_rows && r->rows >= q->max_rows) { r->truncated = true; break; }
        char base[sizeof t->status], path[sizeof t->status + 40];
        if (!base_path(t, base, sizeof base) || snprintf(path, sizeof path, "%s?partition=%u", base, n) >= (int)sizeof path) return unknown(r);
        t->service.web.method = NULL;
        Buf part = { 0 };
        bool ok = fetch(s, t, path, NULL, true, false, true, &part, r);
        if (!ok) { free(part.data); return false; }
        int code = t->service.web.code;
        if (code != 200) { bool res = refused(s, &part, code, sql, r); free(part.data); return res; }
        Buf plain = { 0 };
        const Buf *got = &part;
        // Snowflake gzips the partition bodies and labels them Content-Encoding: gzip.
        if (part.len >= 2 && (unsigned char)part.data[0] == 0x1f && (unsigned char)part.data[1] == 0x8b) {
            if (!inflate_memory((const uint8_t *)part.data, part.len, 1, &plain, (size_t)snowflake_about.most << 20)) {
                free(plain.data);
                free(part.data);
                char why[200];
                snprintf(why, sizeof why, "The Snowflake answer could not be read. %s", snowflake_about.smaller);
                return service_fail(r, BQL_ERROR, "", why);
            }
            got = &plain;
        }
        Json pa = { got->data, got->data + got->len }, pf[TOP_FIELDS];
        bool shape = got->len && json_fields(&pa, top_names, pf, TOP_FIELDS);
        if (shape) { json_skip(&pa); if (pa.p != pa.end) shape = false; }
        if (!shape) { free(plain.data); free(part.data); return unknown(r); }
        bool good = parse_rows(r, pf[TOP_DATA], q->max_rows);
        free(plain.data);
        free(part.data);
        if (!good) return unknown(r);
    }
    r->affected = r->rows;
    return true;
}

// Builds the statement with its placeholders numbered, and turns a null parameter into SQL so no binding is needed for it.
static void sql_and_bindings(const char *sql, uint32_t params, const char **values, const uint32_t *sizes, Buf *out, Buf *binds, uint32_t *bound) {
    uint32_t at = 0;
    for (const char *p = sql; *p;) {
        if (*p == '\'' || *p == '"') {
            const char *end = over_quote(p, *p == '\'');
            buf_add(out, p, (size_t)(end - p));
            p = end;
            continue;
        }
        if ((p[0] == '-' && p[1] == '-') || (p[0] == '/' && p[1] == '/') || (p[0] == '/' && p[1] == '*')) {
            const char *end = over_space(p, 'f');
            buf_add(out, p, (size_t)(end - p));
            p = end;
            continue;
        }
        if (*p == '$') {
            const char *mark = p + 1;
            while (letter(*mark) || isdigit((unsigned char)*mark)) mark++;
            if (*mark == '$' && !isdigit((unsigned char)p[1])) {
                size_t wide = (size_t)(mark - p) + 1;
                const char *end = mark + 1;
                while (*end && strncmp(end, p, wide) != 0) end++;
                if (*end) end += wide;
                buf_add(out, p, (size_t)(end - p));
                p = end;
                continue;
            }
        }
        if (*p == '?' && at < params) {
            if (!values[at]) { buf_say(out, "NULL"); at++; p++; continue; }
            size_t n = sizes ? sizes[at] : strlen(values[at]);
            bool whole = n > 0;
            size_t k = 0;
            if (whole && values[at][0] == '-') k = 1;
            if (k == n) whole = false;
            for (; whole && k < n; k++) if (!isdigit((unsigned char)values[at][k])) whole = false;
            uint32_t number = *bound + 1;
            if (*bound) buf_say(binds, ",");
            char key[64];
            snprintf(key, sizeof key, "\"%u\":{\"type\":\"%s\",\"value\":", number, whole ? "FIXED" : "TEXT");
            buf_say(binds, key);
            json_text(binds, values[at], n);
            buf_say(binds, "}");
            (*bound)++;
            buf_add(out, "?", 1);
            at++;
            p++;
            continue;
        }
        buf_add(out, p, 1);
        p++;
    }
    buf_add(out, "", 1);
    out->len--;
}

// The statement and the things it runs with, as JSON. The server takes the short wait, so a long one comes back as a handle to poll.
static void body_for(Snowflake *t, const char *sql, uint32_t params, const char **values, const uint32_t *sizes, Buf *out) {
    Buf stmt = { 0 }, binds = { 0 };
    uint32_t bound = 0;
    sql_and_bindings(sql, params, values, sizes, &stmt, &binds, &bound);
    buf_say(out, "{\"statement\":");
    json_text(out, stmt.data ? stmt.data : "", stmt.len);
    if (t->database && *t->database) { buf_say(out, ",\"database\":"); json_text(out, t->database, strlen(t->database)); }
    if (t->schema && *t->schema) { buf_say(out, ",\"schema\":"); json_text(out, t->schema, strlen(t->schema)); }
    if (t->warehouse && *t->warehouse) { buf_say(out, ",\"warehouse\":"); json_text(out, t->warehouse, strlen(t->warehouse)); }
    if (t->role && *t->role) { buf_say(out, ",\"role\":"); json_text(out, t->role, strlen(t->role)); }
    if (bound) {
        buf_say(out, ",\"bindings\":{");
        buf_add(out, binds.data, binds.len);
        buf_say(out, "}");
    }
    buf_say(out, "}");
    buf_add(out, "", 1);
    free(stmt.data);
    free(binds.data);
}

static bool ask(Session *s, Request *q, const char *sql, uint32_t params, const char **values, const uint32_t *sizes, bool read, Result *r) {
    Snowflake *t = s->conn;
    if (!t) return service_fail(r, BQL_LOST, "", "The connection to Snowflake is gone.");
    Buf body = { 0 }, reply = { 0 };
    body_for(t, sql, params, values, sizes, &body);
    t->status[0] = t->handle[0] = 0;
    Service *v = &t->service;
    // The request carries the statement, so a stop waits for the answer before it can ask for a cancel.
    service_hold(s, v, true);
    bool ok = fetch(s, t, "/api/v2/statements?async=true", body.data, read, false, true, &reply, r);
    service_hold(s, v, false);
    free(body.data);
    if (!ok) { free(reply.data); return false; }
    int code = v->web.code;
    if (code == 202) {
        Json all = { reply.data, reply.data + reply.len }, f[TOP_FIELDS];
        bool shape = reply.len && json_fields(&all, top_names, f, TOP_FIELDS);
        if (shape) { json_skip(&all); if (all.p != all.end) shape = false; }
        if (!shape || !set_target(t, f[TOP_HANDLE], f[TOP_STATUS])) { free(reply.data); return unknown(r); }
        if (!poll_status(s, t, sql, r, &reply)) { free(reply.data); return false; }
        code = v->web.code;
    }
    if (code != 200) {
        bool res = refused(s, &reply, code, sql, r);
        free(reply.data);
        return res;
    }
    ok = read_answer(s, t, q, sql, &reply, r);
    free(reply.data);
    return ok;
}

// ---- statements

// Snowflake has no read-only transaction, so the whole statement is checked here: one reading statement only, and
// nothing that calls out at the top level.
static bool reads_only(const char *sql) {
    static const char *const starts[] = { "select", "with", "table", "values", "show", "describe", "desc", "explain", NULL };
    static const char *const writes[] = { "insert", "update", "delete", "merge", "replace", "copy", "put", "get", "call",
        "create", "alter", "drop", "truncate", "grant", "revoke", "execute", "undrop", "use", "system$*", NULL };
    static const char *const always[] = { "call", "put", "get", "copy", "insert", "update", "delete", "merge", "create",
        "alter", "drop", "truncate", "grant", "revoke", "execute", "undrop", NULL };
    const char *p = over_space(sql, 'f');
    if (!letter(*p)) return false;
    const char *from = p;
    while (inner(*p)) p++;
    size_t n = (size_t)(p - from);
    if (!named(from, n, starts)) return false;
    bool with = n == 4 && !strncasecmp(from, "with", 4), selected = false;
    int deep = 0;
    while (*p) {
        p = over_space(p, 'f');
        char c = *p;
        if (!c) break;
        if (c == '\'' || c == '"') { p = over_quote(p, c == '\''); continue; }
        if (c == '$') {
            const char *mark = p + 1;
            while (letter(*mark) || isdigit((unsigned char)*mark)) mark++;
            if (*mark == '$' && !isdigit((unsigned char)p[1])) {
                size_t wide = (size_t)(mark - p) + 1;
                const char *end = mark + 1;
                while (*end && strncmp(end, p, wide) != 0) end++;
                p = *end ? end + wide : end;
            } else p++;
            continue;
        }
        if (c == '(') { deep++; p++; continue; }
        if (c == ')') { if (deep) deep--; p++; continue; }
        if (c == ';') {
            if (deep) { p++; continue; }
            if (*over_space(p + 1, 'f')) return false;
            break;
        }
        if (!letter(c)) { p++; continue; }
        from = p;
        while (inner(*p)) p++;
        n = (size_t)(p - from);
        if (deep) continue;
        if (n == 6 && !strncasecmp(from, "select", 6)) selected = true;
        if (!named(from, n, writes)) continue;
        if (with || named(from, n, always) || *over_space(p, 'f') != '(') return false;
    }
    return !with || selected;
}

static bool parse_ident(const char **at, Buf *out) {
    const char *p = over_space(*at, 'f');
    if (*p == '"') {
        p++;
        for (;;) {
            if (!*p) return false;
            if (*p == '"') {
                if (p[1] == '"') { buf_add(out, "\"", 1); p += 2; continue; }
                p++;
                break;
            }
            buf_add(out, p, 1);
            p++;
        }
    } else {
        const char *from = p;
        while (*p && !isspace((unsigned char)*p) && *p != ';' && *p != '.') { char c = (char)toupper((unsigned char)*p); buf_add(out, &c, 1); p++; }
        if (p == from) return false;
    }
    buf_add(out, "", 1);
    *at = p;
    return true;
}

// `use database`, `use schema`, `use warehouse` and `use role` only change the context we send with every statement.
static bool use_line(Snowflake *t, const char *sql) {
    static const char *const kinds[] = { "database", "schema", "warehouse", "role" };
    const char *p = over_space(sql, 'f');
    if (strncasecmp(p, "use", 3) != 0 || inner(p[3])) return false;
    p = over_space(p + 3, 'f');
    size_t n = 0;
    while (inner(p[n])) n++;
    int kind = -1;
    for (int i = 0; i < 4; i++) if (strlen(kinds[i]) == n && !strncasecmp(p, kinds[i], n)) kind = i;
    if (kind < 0) return false;
    p = over_space(p + n, 'f');
    Buf first = { 0 }, second = { 0 };
    bool ok = parse_ident(&p, &first), dotted = false;
    if (ok && kind == 1) {
        const char *q = over_space(p, 'f');
        if (*q == '.') {
            p = q + 1;
            ok = parse_ident(&p, &second);
            dotted = true;
        }
    }
    if (ok) {
        p = over_space(p, 'f');
        if (*p == ';') p++;
        p = over_space(p, 'f');
        if (*p) ok = false;
    }
    if (ok) {
        if (kind == 0) { swap_text(&t->database, first.data ? first.data : ""); swap_text(&t->schema, ""); }
        else if (kind == 1 && dotted) {
            swap_text(&t->database, first.data ? first.data : "");
            swap_text(&t->schema, second.data ? second.data : "");
        } else if (kind == 1) swap_text(&t->schema, first.data ? first.data : "");
        else if (kind == 2) swap_text(&t->warehouse, first.data ? first.data : "");
        else swap_text(&t->role, first.data ? first.data : "");
    }
    free(first.data);
    free(second.data);
    return ok;
}

static bool one(Session *s, Request *q, const Statement *st, Result *r) {
    Snowflake *t = s->conn;
    bool read = (q->flags & BQL_READ_ONLY) != 0;
    if (use_line(t, st->sql)) { r->affected = 0; return true; }
    const char *no = NULL;
    if (read) {
        no = !reads_only(st->sql) ? "Only reading is allowed here, and this statement does more than read."
            : reaches_out(st->sql, 'f', true, false, s->agent);
    }
    if (no) {
        result_fail(r, BQL_ERROR, no);
        free(r->code);
        r->code = copy_text("reading");
        return false;
    }
    return ask(s, q, st->sql, st->params, st->values, st->sizes, read, r);
}

static void snowflake_run(Session *s, Request *q, Result *r) {
    // There are no transactions here, so statements run one after another and the first failure ends it.
    for (uint32_t i = 0; i < q->statements; i++) {
        const Statement *st = &q->list[i];
        if (!(q->flags & BQL_READ_ONLY)) s->stage = 2;
        if (i) { result_columns(r, 0); r->affected = 0; }
        bool ok = one(s, q, st, r);
        if (ok && st->expected >= 0 && r->affected != (uint64_t)st->expected) {
            bool many = r->columns && r->rows > (uint64_t)st->expected;
            ok = service_fail(r, BQL_ERROR, "conflict", many ? "More than one row looks exactly like this one, so nothing was changed." : "The row may have been changed or deleted by someone else, so it was left alone.");
        }
        if (!ok) { r->failed_at = i; return; }
        result_step(s, q, r, i);
    }
}

// ---- the connection

static bool aside(Session *s, const char *sql, Result *r) {
    Request q = { .max_rows = 1 };
    Result *said = result_new();
    bool ok = ask(s, &q, sql, 0, NULL, NULL, true, said);
    if (!ok && r) service_fail(r, said->status, said->code ? said->code : "", said->error ? said->error : "");
    result_drop(said);
    return ok;
}

// libpq refuses options it does not know, and Snowflake keeps its warehouse and role in this text. Reads one out and
// takes it out of the text the other code parses.
static char *take_option(char **target, const char *name) {
    const char *text = *target, *p = text;
    Buf kept = { 0 };
    char *found = NULL;
    while (*p) {
        while (isspace((unsigned char)*p)) { buf_add(&kept, p, 1); p++; }
        if (!*p) break;
        const char *start = p, *key = p;
        while (*p && *p != '=' && !isspace((unsigned char)*p)) p++;
        size_t key_n = (size_t)(p - key);
        while (isspace((unsigned char)*p)) p++;
        if (*p != '=') { buf_add(&kept, start, (size_t)(p - start)); continue; }
        p++;
        while (isspace((unsigned char)*p)) p++;
        Buf val = { 0 };
        if (*p == '\'') {
            p++;
            while (*p && *p != '\'') {
                if (*p == '\\' && p[1]) p++;
                buf_add(&val, p, 1);
                p++;
            }
            if (*p == '\'') p++;
        } else {
            while (*p && !isspace((unsigned char)*p)) { buf_add(&val, p, 1); p++; }
        }
        buf_add(&val, "", 1);
        if (key_n == strlen(name) && !strncasecmp(key, name, key_n)) {
            free(found);
            found = val.data;
        } else {
            free(val.data);
            buf_add(&kept, start, (size_t)(p - start));
        }
    }
    if (!found) found = copy_text("");
    buf_add(&kept, "", 1);
    kept.len--;
    free(*target);
    *target = kept.data ? kept.data : copy_text("");
    return found;
}

// Snowflake stores unquoted names in capitals; a name in double quotes keeps its case.
static void fold_ident(char **into, const char *raw) {
    Buf b = { 0 };
    if (*raw == '"') {
        for (const char *p = raw + 1; *p; p++) {
            if (*p == '"') {
                if (p[1] == '"') { buf_add(&b, "\"", 1); p++; continue; }
                break;
            }
            buf_add(&b, p, 1);
        }
    } else {
        for (const char *p = raw; *p; p++) { char c = (char)toupper((unsigned char)*p); buf_add(&b, &c, 1); }
    }
    buf_add(&b, "", 1);
    swap_text(into, b.data ? b.data : "");
    free(b.data);
}

static bool snowflake_open(Session *s, Result *r) {
    Snowflake *t = calloc(1, sizeof *t);
    if (!t) abort();
    t->service = (Service){ .about = &snowflake_about, .web = { .wire = { .fd = -1 } } };
    // Work on a copy: a reconnect uses this same target again, and must still find warehouse and role in it.
    char *origin = copy_text(s->target);
    char *target = copy_text(s->target);
    char *warehouse = take_option(&target, "warehouse");
    char *role = take_option(&target, "role");
    free(s->target);
    s->target = target;
    t->origin = origin;
    if (!service_address(s, &t->service.address, "localhost")) {
        restore_target(s, t);
        free(warehouse);
        free(role);
        drop(t);
        return service_fail(r, BQL_LOST, "", "The host or the port of this Snowflake server is not an address.");
    }
    // A bare account name is completed the way Snowflake's own addresses are.
    const char *tail = ".snowflakecomputing.com";
    size_t n = strlen(t->service.address.host), tail_n = strlen(tail);
    bool here = web_here(t->service.address.host) || !strcmp(t->service.address.host, "::1");
    bool tailed = n >= tail_n && !strcasecmp(t->service.address.host + n - tail_n, tail);
    if (!here && !tailed) {
        if (n + tail_n >= sizeof t->service.address.host) {
            restore_target(s, t);
            free(warehouse);
            free(role);
            drop(t);
            return service_fail(r, BQL_LOST, "", "The host or the port of this Snowflake server is not an address.");
        }
        strcpy(t->service.address.host + n, tail);
    }
    char *db = wire_setting(s->target, "dbname", "");
    char *slash = strchr(db, '/');
    if (slash) { *slash = 0; fold_ident(&t->schema, slash + 1); }
    fold_ident(&t->database, db);
    free(db);
    fold_ident(&t->warehouse, warehouse);
    fold_ident(&t->role, role);
    free(warehouse);
    free(role);
    if (!introduce(s, t, r)) { restore_target(s, t); drop(t); return false; }
    pthread_mutex_lock(&s->lock);
    s->conn = t;
    pthread_mutex_unlock(&s->lock);
    if (aside(s, "SELECT 1", r)) return true;
    pthread_mutex_lock(&s->lock);
    s->conn = NULL;
    pthread_mutex_unlock(&s->lock);
    service_disconnect(s, &t->service);
    restore_target(s, t);
    drop(t);
    r->status = r->status == BQL_CANCELLED ? BQL_CANCELLED : BQL_LOST;
    return false;
}

static void snowflake_close(Session *s) {
    pthread_mutex_lock(&s->lock);
    Snowflake *t = s->conn;
    s->conn = NULL;
    pthread_mutex_unlock(&s->lock);
    if (!t) return;
    service_disconnect(s, &t->service);
    restore_target(s, t);
    drop(t);
}

static void snowflake_cancel(Session *s) { if (s->conn) service_cancel(&((Snowflake *)s->conn)->service); }
static void snowflake_cut(Session *s) { if (s->conn) service_cut(&((Snowflake *)s->conn)->service); }

const Engine snowflake_engine = { snowflake_open, snowflake_run, snowflake_close, snowflake_cancel, snowflake_cut, .speaks = 'f', .title = "Snowflake", .lasting = true };
