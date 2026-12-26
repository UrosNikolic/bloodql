// Reads the text of a statement before it goes to Cloudflare, which has no way to allow only reading.
#include "d1.h"
#include "reading.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// SQLite ends a comment at the first closing mark. It does not nest comments or treat # as a comment.
const char *d1_space(const char *p) {
    for (;;) {
        if (isspace((unsigned char)*p)) p++;
        else if (*p == '-' && p[1] == '-') p += strcspn(p, "\n");
        else if (*p == '/' && p[1] == '*') {
            const char *end = strstr(p + 2, "*/");
            if (!end) return p + strlen(p);
            p = end + 2;
        } else return p;
    }
}

const char *d1_word(const char *p) {
    while (inner(*p)) p++;
    return p;
}

static bool d1_pragma(const char *p) {
    static const char *const tables[] = { "table_list", "table_info", "table_xinfo", "foreign_key_list",
        "foreign_key_check", "index_list", "index_info", "index_xinfo", "quick_check", NULL };
    static const char *const settings[] = { "data_version", "page_size", "encoding", "foreign_keys",
        "defer_foreign_keys", "legacy_alter_table", "case_sensitive_like", "ignore_check_constraints",
        "recursive_triggers", "reverse_unordered_selects", NULL };
    const char *end = d1_word(p);
    if (*d1_space(end) == '.') { p = d1_space(d1_space(end) + 1); end = d1_word(p); }
    const char *next = d1_space(end);
    if (named(p, end - p, tables)) return true;
    return (!*next || *next == ';') && named(p, end - p, settings);
}

size_t d1_length(const char *sql) {
    const char *p = d1_space(sql), *end = p;
    while (*p && *p != ';') {
        if (*p == '\'' || *p == '"' || *p == '`') p = over_quote(p, false);
        else if (*p == '[') { p += strcspn(p, "]"); if (*p) p++; }
        else p++;
        end = p;
        p = d1_space(p);
    }
    return (size_t)(end - sql);
}

// Whether Cloudflare would round this whole number on its way in, so that it has to travel as a text.
static bool d1_large(const char *v) {
    if (!v || strspn(v, "+-0123456789") != strlen(v)) return false;
    char *end;
    errno = 0;
    long long n = strtoll(v, &end, 10);
    return end != v && !*end && !errno && (n > D1_SAFE || n < -D1_SAFE);
}

// Looks through the whole text, also at what follows a WITH. Texts in quotes and comments stay as they are.
bool d1_sql(const Statement *st, bool read, Buf *out, D1Looks *looks, Result *r) {
    static const char *const reads[] = { "select", "values", NULL };
    static const char *const writes[] = { "insert", "update", "delete", "replace", NULL };
    *looks = (D1Looks){ 0 };
    const char *from = st->sql, *p = d1_space(from), *lead = p;
    while (*lead == '(') lead = d1_space(lead + 1);
    const char *end = d1_word(lead);
    size_t n = (size_t)(end - lead);
    bool with = n == 4 && !strncasecmp(lead, "with", n);
    bool pragma = n == 6 && !strncasecmp(lead, "pragma", n);
    bool create = n == 6 && !strncasecmp(lead, "create", n);
    bool harmless = (n == 7 && !strncasecmp(lead, "explain", n)) || (pragma && d1_pragma(d1_space(end)));
    looks->query = named(lead, n, reads);
    looks->changes = named(lead, n, writes);
    if (read && !with && !looks->query && !harmless) goto refused;
    bool trigger = false;
    int depth = 0, words = 0, blocks = 0;
    while (*p) {
        if (*p == '\'' || *p == '"' || *p == '`') p = over_quote(p, false);
        else if (*p == '[') { p += strcspn(p, "]"); if (*p) p++; }
        else if (!strncmp(p, "@num", 4) && isdigit((unsigned char)p[4])) {
            char *after;
            unsigned long i = strtoul(p + 4, &after, 10);
            if (!i || i > D1_PARAMS || i > st->params || inner(*after) || *after == '(' || *after == ':') goto limits;
            looks->numbers[i - 1] = true;
            web_push(out, from, (size_t)(p - from));
            if (d1_large(st->values[i - 1])) {
                char cast[40];
                snprintf(cast, sizeof cast, "CAST(?%lu AS INTEGER)", i);
                web_say(out, cast);
                looks->numbers[i - 1] = false;
                from = after;
            } else {
                web_say(out, "?");
                from = p + 4;
            }
            p = after;
        } else if (letter(*p)) {
            end = d1_word(p);
            n = (size_t)(end - p);
            words++;
            // The statements inside of a trigger end with a semicolon as well.
            if (create && !depth && words <= 5 && n == 7 && !strncasecmp(p, "trigger", n)) trigger = true;
            if (trigger) {
                if (n == 5 && !strncasecmp(p, "begin", n)) blocks++;
                else if (blocks && n == 4 && !strncasecmp(p, "case", n)) blocks++;
                else if (blocks && n == 3 && !strncasecmp(p, "end", n)) blocks--;
            }
            if (with && !depth) {
                looks->changes = named(p, n, writes);
                looks->query = named(p, n, reads);
                with = !looks->changes && !looks->query;
                if (read && looks->changes) goto refused;
            }
            p = end;
        } else {
            if (*p == ';' && !blocks && *d1_space(p + 1)) return d1_fail(r, BQL_ERROR, "", "Only one statement can run here.");
            if (read && pragma && *p == '=') goto refused;
            // The other ways of SQLite to name a value may hold parentheses.
            if (read && strchr("$@:", *p)) return d1_fail(r, BQL_ERROR, "", "Write values as ? here, since names for them do not work in Cloudflare D1.");
            if (*p == '(') depth++;
            if (*p == ')') depth--;
            p++;
        }
        p = d1_space(p);
    }
    if (read && !looks->query && !harmless) goto refused;
    web_push(out, from, (size_t)(p - from));
    if (out->len <= D1_SQL && st->params <= D1_PARAMS) return true;
limits:
    return d1_fail(r, BQL_ERROR, "", "Cloudflare D1 takes at most 100,000 bytes and 100 values in one statement. Make it shorter.");
refused:
    return d1_fail(r, BQL_ERROR, "reading", "Only reading is allowed here.");
}

void d1_number(Buf *out, const char *p, size_t n) {
    while (n && isspace((unsigned char)*p)) { p++; n--; }
    while (n && isspace((unsigned char)p[n - 1])) n--;
    if (n && *p == '+') { p++; n--; }
    if (n && (*p == '-' || isdigit((unsigned char)*p)) && is_json(p, n)) { web_push(out, p, n); return; }
    // Such as `.5` or `007`, which JSON has no way to write.
    char text[64], *end;
    if (n && n < sizeof text) {
        memcpy(text, p, n);
        text[n] = 0;
        errno = 0;
        double real = strtod(text, &end);
        if (!*end && !errno && isfinite(real) && fabs(real) < 9007199254740992.0) {
            web_push(out, text, (size_t)snprintf(text, sizeof text, "%.17g", real));
            return;
        }
    }
    json_text(out, p, n);
}

bool d1_dropped_earlier(const Request *q, uint32_t at, const char *type, const char *name) {
    size_t tlen = strlen(type);
    for (uint32_t k = 0; k < at; k++) {
        const char *p = d1_space(q->list[k].sql), *end = d1_word(p);
        if ((size_t)(end - p) != 4 || strncasecmp(p, "drop", 4)) continue;
        p = d1_space(end);
        end = d1_word(p);
        if ((size_t)(end - p) != tlen || strncasecmp(p, type, tlen)) continue;
        p = d1_space(end);
        end = d1_word(p);
        if ((size_t)(end - p) == 2 && !strncasecmp(p, "if", 2)) {
            p = d1_space(end);
            end = d1_word(p);
            if ((size_t)(end - p) != 6 || strncasecmp(p, "exists", 6)) continue;
            p = d1_space(end);
        }
        // Skip optional `main.` schema qualifier before the object name.
        if (!strncasecmp(p, "main", 4) && !inner(p[4]) && *d1_space(p + 4) == '.') p = d1_space(d1_space(p + 4) + 1);
        Buf id = { 0 };
        if (*p == '"' || *p == '`' || *p == '\'') {
            char quote = *p++;
            while (*p) {
                if (*p == quote && p[1] == quote) { web_push(&id, p, 1); p += 2; }
                else if (*p == quote) break;
                else web_push(&id, p++, 1);
            }
        } else if (*p == '[') {
            p++;
            web_push(&id, p, strcspn(p, "]"));
        } else {
            end = d1_word(p);
            web_push(&id, p, (size_t)(end - p));
        }
        bool match = id.data && !strcasecmp(id.data, name);
        free(id.data);
        if (match) return true;
    }
    return false;
}
