#include "hiding.h"
#include "convex_id.h"
#include "reading.h"

#include <ctype.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// ---- Names ----

// Words that follow each other in the name of a column. The first ones count even when an ending says otherwise.
static const char *const ALWAYS[] = { "national id", "tax id", "social security", "medical record", "passport", "ssn", "iban", "date of birth", NULL };
static const char *const PERSONAL[] = { "email", "mail", "e mail", "phone", "telephone", "cellphone", "fax", "msisdn", "mobile number",
    "birthday", "birthdate", "birth date", "birth", "dob", "surname", "first name", "last name", "full name", "middle name", "given name",
    "family name", "maiden name", "firstname", "lastname", "fullname", "middlename", "password", "passwd", "pwd", "secret", "cvv", "cvc",
    "salary", "card number", "credit card", "account number", "routing number", "address", "street", "postcode", "postal code", "zip code", "zipcode",
    "license number", "licence number", "api key", "private key", "token", "ip", NULL };
// Names that only tell something about such a column.
static const char *const ENDS[] = { "at", "on", "count", "id", "ids", "verified", "confirmed", "sent", "enabled", "status", "type", "kind",
    "template", "valid", "expires", "expiry", "opens", "clicks", "length", NULL };
static const char *const STARTS[] = { "is", "has", "num", "wants", "can", NULL };

static bool one_of(const char *p, size_t n, const char *const *list) {
    for (; *list; list++) if (strlen(*list) == n && strncasecmp(p, *list, n) == 0) return true;
    return false;
}

// Whether `words` has `phrase` in it, as whole words.
static bool has_words(const char *words, const char *phrase) {
    size_t n = strlen(phrase);
    for (const char *p = words; (p = strstr(p, phrase)); p++)
        if ((p == words || p[-1] == ' ') && (p[n] == 0 || p[n] == ' ')) return true;
    return false;
}

// first_name, firstName, FIRST-NAME and "First name" are all `first name`.
static size_t to_words(const char *name, size_t n, char *out, size_t room) {
    size_t at = 0;
    for (size_t i = 0; i < n && at + 2 < room; i++) {
        unsigned char c = (unsigned char)name[i];
        bool apart = !isalnum(c) && c < 128;
        bool hump = isupper(c) && i && (islower((unsigned char)name[i - 1]) || (i + 1 < n && isupper((unsigned char)name[i - 1]) && islower((unsigned char)name[i + 1])));
        if ((apart || hump) && at && out[at - 1] != ' ') out[at++] = ' ';
        if (!apart) out[at++] = (char)tolower(c);
    }
    while (at && out[at - 1] == ' ') at--;
    out[at] = 0;
    return at;
}

static bool matches(const char *p, size_t n, const char *name, size_t m) {
    if (!n) return !m;
    if (*p == '*') {
        for (size_t i = 0; i <= m; i++) if (matches(p + 1, n - 1, name + i, m - i)) return true;
        return false;
    }
    return m && tolower((unsigned char)*p) == tolower((unsigned char)*name) && matches(p + 1, n - 1, name + 1, m - 1);
}

bool hidden_name(const char *own, const char *name, size_t n) {
    // ClickHouse calls a column users.badge when two tables have it.
    size_t dot = n;
    while (dot && name[dot - 1] != '.') dot--;
    for (const char *p = own; p && *p; ) {
        const char *end = p + strcspn(p, "\n");
        if (end > p + 1 && (matches(p + 1, (size_t)(end - p) - 1, name, n) || (dot && matches(p + 1, (size_t)(end - p) - 1, name + dot, n - dot)))) return *p == '+';
        p = *end ? end + 1 : end;
    }
    char words[256];
    if (!to_words(name, n, words, sizeof words)) return false;
    for (const char *const *w = ALWAYS; *w; w++) if (has_words(words, *w)) return true;
    const char *last = strrchr(words, ' ');
    const char *first = strchr(words, ' ');
    if (last && one_of(last + 1, strlen(last + 1), ENDS)) return false;
    if (first && one_of(words, (size_t)(first - words), STARTS)) return false;
    for (const char *const *w = PERSONAL; *w; w++) if (has_words(words, *w)) return true;
    return false;
}

// Small letters for the big ones of Latin, Greek and Cyrillic, and i and k for the two that MySQL takes for them.
static unsigned small(unsigned c) {
    if (c == 0x130) return 'i';
    if (c == 0x212A) return 'k';
    if ((c >= 0xC0 && c <= 0xDE && c != 0xD7) || (c >= 0x391 && c <= 0x3AB) || (c >= 0x410 && c <= 0x42F)) return c + 32;
    if (c >= 0x400 && c <= 0x40F) return c + 80;
    if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E)) return c + (c & 1);
    if ((c >= 0x100 && c <= 0x177) || (c >= 0x460 && c <= 0x4BF) || (c >= 0x1E00 && c <= 0x1EFF)) return c | 1;
    return c;
}

static size_t in_small(const char *name, size_t n, char *out, size_t room) {
    size_t at = 0;
    for (size_t i = 0; i < n && at + 4 < room; ) {
        const unsigned char *b = (const unsigned char *)name + i;
        unsigned c = 0;
        size_t more = 1;
        if ((b[0] & 0xE0) == 0xC0 && i + 1 < n) { c = (b[0] & 0x1Fu) << 6 | (b[1] & 0x3Fu); more = 2; }
        else if ((b[0] & 0xF0) == 0xE0 && i + 2 < n) { c = (b[0] & 0x0Fu) << 12 | (b[1] & 0x3Fu) << 6 | (b[2] & 0x3Fu); more = 3; }
        c = small(c);
        if (more == 1) out[at++] = (char)tolower(b[0]);
        else if (c < 0x80) out[at++] = (char)c;
        else if (c < 0x800) { out[at++] = (char)(0xC0 | c >> 6); out[at++] = (char)(0x80 | (c & 63)); }
        else { out[at++] = (char)(0xE0 | c >> 12); out[at++] = (char)(0x80 | (c >> 6 & 63)); out[at++] = (char)(0x80 | (c & 63)); }
        i += more;
    }
    out[at] = 0;
    return at;
}

// The same for a name in a statement. MySQL and SQL Server find a column by more than one spelling of its name.
static bool hidden_here(const char *own, const char *name, size_t n, char engine) {
    char plain[256];
    if (hidden_name(own, name, n)) return true;
    if (engine != 't' && engine != 'm') return false;
    size_t many = engine == 't' ? tsql_plain(name, n, plain, sizeof plain) : 0;
    if (many && hidden_name(own, plain, many)) return true;
    bool ascii = true;
    for (size_t i = 0; i < n; i++) if ((unsigned char)name[i] >= 128) ascii = false;
    if (ascii) return false;
    // What a person wrote down can have such letters as well.
    char *low = malloc(own ? strlen(own) * 2 + 8 : 8);
    if (!low) abort();
    in_small(own ? own : "", own ? strlen(own) : 0, low, own ? strlen(own) * 2 + 8 : 8);
    many = in_small(name, n, plain, sizeof plain);
    bool yes = hidden_name(low, plain, many);
    free(low);
    return yes;
}

// ---- Values ----

static bool mail_char(char c) { return isalnum((unsigned char)c) || strchr("._%+-", c) || (unsigned char)c >= 128; }

// An address anywhere in a text, such as in a note or in JSON.
static bool has_mail(const char *p, size_t n) {
    const char *end = p + n;
    for (const char *at = p; (at = memchr(at, '@', (size_t)(end - at))); at++) {
        if (at == p || !at[-1] || !mail_char(at[-1])) continue;
        const char *q = at + 1, *dot = NULL;
        while (q < end && *q && (isalnum((unsigned char)*q) || *q == '-' || *q == '.' || (unsigned char)*q >= 128)) { if (*q == '.' && q > at + 1) dot = q; q++; }
        // A dot may also end the sentence.
        if (dot && q - dot == 1) { q = dot; dot = NULL; for (const char *b = at + 2; b < q; b++) if (*b == '.') dot = b; }
        if (dot && q - dot > 2) return true;
    }
    return false;
}

// A number with its country code anywhere in a text, such as +381 64 123 4567.
static bool has_phone(const char *p, size_t n) {
    const char *end = p + n;
    for (const char *at = p; (at = memchr(at, '+', (size_t)(end - at))); at++) {
        if (at > p && isalnum((unsigned char)at[-1])) continue;
        size_t digits = 0;
        const char *q = at + 1;
        for (; q < end; q++) {
            if (isdigit((unsigned char)*q)) digits++;
            else if (!digits || !strchr(" -.()/", *q) || !*q || (strchr(" -.", q[-1]) && *q != '(')) break;
        }
        if (digits >= 8 && digits <= 15) return true;
    }
    return false;
}

static bool is_card(const char *d, size_t n) {
    if ((n != 13 && n != 14 && n != 15 && n != 16 && n != 19) || d[0] < '3' || d[0] > '6') return false;
    unsigned sum = 0;
    for (size_t i = 0; i < n; i++) {
        unsigned v = (unsigned)(d[n - 1 - i] - '0');
        if (i % 2) { v *= 2; if (v > 9) v -= 9; }
        sum += v;
    }
    return sum % 10 == 0;
}

static bool is_iban(const char *p, size_t n) {
    char s[40];
    size_t m = 0;
    for (size_t i = 0; i < n; i++) { if (p[i] == ' ') continue; if (m == 34 || !isalnum((unsigned char)p[i])) return false; s[m++] = (char)toupper((unsigned char)p[i]); }
    if (m < 15 || !isalpha((unsigned char)s[0]) || !isalpha((unsigned char)s[1]) || !isdigit((unsigned char)s[2]) || !isdigit((unsigned char)s[3])) return false;
    unsigned rest = 0;
    for (size_t i = 0; i < m; i++) {
        char c = s[(i + 4) % m];
        rest = isdigit((unsigned char)c) ? (rest * 10 + (unsigned)(c - '0')) % 97 : (rest * 100 + (unsigned)(c - 'A') + 10) % 97;
    }
    return rest == 1;
}

bool personal_value(const char *p, size_t n, bool text) {
    // Numbers, dates and the like cannot be told from ids.
    if (!text || n < 6) return false;
    if (has_mail(p, n) || has_phone(p, n)) return true;
    if (n > 40) return false;
    char digits[41];
    size_t d = 0;
    bool plain = true;
    for (size_t i = 0; i < n; i++) {
        if (isdigit((unsigned char)p[i])) digits[d++] = p[i];
        else if (!strchr(" -().+/", p[i]) || !p[i] || (p[i] == '+' && i)) { plain = false; break; }
    }
    // One id of Convex in a few hundred would pass for the number of a bank account.
    if (!plain) return is_iban(p, n) && !convex_is_id(p, n);
    if (p[0] == '+') return d >= 8 && d <= 15;
    if (p[0] == '(') return d >= 9 && d <= 11;
    if (n == 11 && p[3] == '-' && p[6] == '-' && d == 9) return true;
    // 415-555-0132
    if (n == 12 && d == 10 && p[3] == p[7] && (p[3] == '-' || p[3] == '.')) return true;
    return is_card(digits, d);
}

// ---- Statements ----

enum { WORD, QUOTED, TEXT, NUMBER, SIGN };
// `label` is a word that can only be a name where it stands, such as behind AS or a dot.
typedef struct { const char *p; size_t n; uint8_t kind; bool label; } Token;
enum { OTHER, LIST, FROM, SET, ARGS };

// Whether a key of a JSON value, however deep, is the name of something hidden.
bool hidden_inside(const char *own, const char *p, size_t n) {
    size_t i = 0;
    while (i < n && isspace((unsigned char)p[i])) i++;
    if (i == n || (p[i] != '{' && p[i] != '[')) return false;
    for (; i < n; i++) {
        // DuckDB writes a struct as {'email': …}, and leaves the quotes of a value as they are.
        if (p[i] == '\'') {
            const char *end = memchr(p + i + 1, '\'', n - i - 1);
            if (end && end + 1 < p + n && end[1] == ':' && hidden_name(own, p + i + 1, (size_t)(end - p) - i - 1)) return true;
            continue;
        }
        if (p[i] != '"') continue;
        size_t from = ++i;
        while (i < n && p[i] != '"') i += p[i] == '\\' ? 2 : 1;
        if (i >= n) return false;
        size_t next = i + 1;
        while (next < n && isspace((unsigned char)p[next])) next++;
        if (next < n && p[next] == ':' && hidden_name(own, p + from, i - from)) return true;
    }
    return false;
}

// The same for the fields that the type of a column names, such as `row(email varchar)`.
bool hidden_field(const char *own, const char *type) {
    const char *p = strchr(type, '(');
    while (p && *p) {
        if (*p == '"' || *p == '`') {
            const char *end = strchr(p + 1, *p);
            if (!end) return false;
            if (hidden_name(own, p + 1, (size_t)(end - p - 1))) return true;
            p = end + 1;
        } else if (isalpha((unsigned char)*p) || *p == '_' || (unsigned char)*p >= 128) {
            const char *from = p;
            while (isalnum((unsigned char)*p) || *p == '_' || *p == '$' || (unsigned char)*p >= 128) p++;
            // A name has its type behind it.
            if (*p == ' ' && hidden_name(own, from, (size_t)(p - from))) return true;
        } else p++;
    }
    return false;
}

static bool is(const Token *t, const char *w) { return t->kind == WORD && !t->label && t->n == strlen(w) && strncasecmp(t->p, w, t->n) == 0; }
static bool sign(const Token *t, char c) { return t->kind == SIGN && *t->p == c; }
// The sign behind the last piece. An empty text or name is not that.
static bool last_one(const Token *t) { return t->kind == SIGN && !t->n; }
static bool is_name(const Token *t) { return t->kind == WORD || t->kind == QUOTED; }
static bool any(const Token *t, const char *const *list) { return t->kind == WORD && !t->label && one_of(t->p, t->n, list); }

static const char *const SHOW_FIRST = "Personal data is hidden here, and this could give some of it away. Show it first, or leave those columns out.";

// Past a number. `riddle` says that letters stand right behind it, which some versions read as the next word.
static const char *over_number(const char *p, bool *riddle) {
    bool hex = p[0] == '0' && p[1] && strchr("xXbBoO", p[1]);
    if (hex) for (p += 2; isxdigit((unsigned char)*p) || *p == '_'; ) p++;
    else {
        while (isdigit((unsigned char)*p) || (*p == '_' && isdigit((unsigned char)p[1]))) p++;
        if (*p == '.') for (p++; isdigit((unsigned char)*p) || (*p == '_' && isdigit((unsigned char)p[1])); ) p++;
        if (*p == 'e' || *p == 'E') {
            const char *power = p + 1 + (p[1] == '+' || p[1] == '-');
            if (isdigit((unsigned char)*power)) for (p = power; isdigit((unsigned char)*p); ) p++;
        }
    }
    *riddle = inner(*p);
    return p;
}

// Splits a statement. The list ends with an empty sign, and begins with one as well. `other` reads a backslash in a text the
// other way, since a setting of the session says whether it keeps the quote behind it.
static Token *split(const char *sql, char engine, bool other, size_t *count, bool *odd) {
    size_t cap = 64, n = 1;
    Token *t = malloc(cap * sizeof *t);
    if (!t) abort();
    t[0] = (Token){ "", 0, SIGN, false };
    Piece one;
    while (engine == 't' && tsql_next(&sql, &one)) {
        if (n + 2 > cap) { cap *= 2; t = realloc(t, cap * sizeof *t); if (!t) abort(); }
        if (one.kind == '?') *odd = true;
        t[n++] = (Token){ one.from, one.len, one.kind == 'w' ? WORD : one.kind == 'n' ? QUOTED : one.kind == 's' ? TEXT : one.kind == '0' ? NUMBER : SIGN, false };
    }
    for (const char *p = over_space(sql, engine); *p; p = over_space(p, engine)) {
        if (n + 2 > cap) { cap *= 2; t = realloc(t, cap * sizeof *t); if (!t) abort(); }
        const char *from = p;
        uint8_t kind = SIGN;
        size_t cut = 0;
        if (*p == '\'') { p = over_quote(p, engine == 'c' || (engine == 'm') != other); kind = TEXT; cut = 1; }
        else if (*p == '"' || (*p == '`' && engine != 'p' && engine != 'd')) { p = over_quote(p, engine == 'c' || (engine == 'm' && *p == '"' && !other)); kind = QUOTED; cut = 1; }
        else if (*p == '[' && engine == 's') { while (*p && *p != ']') p++; if (*p) p++; kind = QUOTED; cut = 1; }
        // DuckDB finds a column by its number as well.
        else if (engine == 'd' && *p == '#') { *odd = true; p++; }
        // What stands for a value in SQLite can have brackets and quotes of its own, and nothing gives one here.
        else if (engine == 's' && strchr("$@#:?", *p)) { *odd = true; p++; }
        else if (*p == '$' && engine != 'm') {
            const char *mark = p + 1;
            while (letter(*mark) || isdigit((unsigned char)*mark)) mark++;
            if (*mark == '$' && !isdigit((unsigned char)p[1])) {
                size_t wide = (size_t)(mark - p) + 1;
                const char *end = mark + 1;
                while (*end && strncmp(end, p, wide) != 0) end++;
                p = *end ? end + wide : end;
                kind = TEXT;
            } else p++;
        } else if (letter(*p)) {
            while (inner(*p)) p++;
            kind = WORD;
            size_t w = (size_t)(p - from);
            if ((engine == 'p' || engine == 'd') && w == 1 && *p == '\'' && strchr("eEbBxXnN", *from)) { p = over_quote(p, *from == 'e' || *from == 'E'); kind = TEXT; }
            // Names and texts written in codes can say anything.
            if ((engine == 'p' || engine == 'd') && w == 1 && (*from == 'u' || *from == 'U') && *p == '&') *odd = true;
        } else if (isdigit((unsigned char)*p)) {
            bool riddle;
            p = over_number(p, &riddle);
            kind = NUMBER;
            // A name can start with a digit in MySQL.
            if (riddle && engine == 'm' && !memchr(from, '.', (size_t)(p - from))) kind = WORD; else if (riddle) *odd = true;
            if (riddle) while (inner(*p)) p++;
        }
        else p++;
        size_t len = (size_t)(p - from);
        if (cut && len >= 2) { from++; len -= 2; if (kind == QUOTED && engine == 'c' && memchr(from, '\\', len)) *odd = true; }
        t[n++] = (Token){ from, len, kind, false };
    }
    t[n] = (Token){ "", 0, SIGN, false };
    // A query can stand behind AS too.
    static const char *const queries[] = { "select", "with", "table", "values", "materialized", "not", NULL };
    static const char *const duck_queries[] = { "from", "pivot", "unpivot", "summarize", NULL };
    for (size_t i = 1; i < n; i++) if (t[i].kind == WORD) t[i].label = sign(&t[i - 1], '.') || (is(&t[i - 1], "as") && !any(&t[i], queries) && !(engine == 'd' && any(&t[i], duck_queries)));
    *count = n;
    return t;
}

// The words in a path such as $.contact.email or {contact,email}.
static bool hidden_path(const char *own, const Token *t, char engine) {
    const char *end = t->p + t->n;
    for (const char *p = t->p; p < end; ) {
        while (p < end && !inner(*p) && *p != '-') p++;
        const char *from = p;
        while (p < end && (inner(*p) || *p == '-' || *p == ' ')) p++;
        if (p > from && hidden_here(own, from, (size_t)(p - from), engine)) return true;
    }
    return false;
}

// Whether the name at `i` is given to what `generate_series(…)` or `unnest(…)` makes, which has no names of its own.
static bool counts_up(const Token *t, size_t i) {
    size_t at = i - 1, deep = 0;
    if (is(&t[at], "as")) at--;
    if (at >= 2 && is(&t[at], "ordinality") && is(&t[at - 1], "with")) at -= 2;
    if (!sign(&t[at], ')')) return false;
    for (; at > 1; at--) {
        if (sign(&t[at], ')')) deep++;
        else if (sign(&t[at], '(') && --deep == 0) return (is(&t[at - 1], "generate_series") || is(&t[at - 1], "unnest")) && !sign(&t[at - 2], '.');
    }
    return false;
}

// The procedures of SQL Server that run nothing somebody wrote.
static bool harmless(const Token *t) {
    static const char *const known[] = { "sp_rename", "sp_addextendedproperty", "sp_updateextendedproperty", "sp_dropextendedproperty", "sp_refreshview",
        "sp_refreshsqlmodule", "sp_updatestats", "sp_configure", NULL };
    if (is(t, "sys") && sign(t + 1, '.')) t += 2;
    return is_name(t) && one_of(t->p, t->n, known) && !sign(t + 1, '.');
}

// What SQL Server alone has that tells the values of a column, or the statements of others.
static bool tells_here(const Token *t, size_t i) {
    static const char *const shows[] = { "query_store_query_text", "query_store_plan", "syscacheobjects", "plan_guides", "sp_executesql", "sp_execute", "sp_prepare", "sp_prepexec", "sp_cursor*", "dm_tran_version_store", "dm_xe_session_targets", "dm_xe_database_session_targets", NULL };
    static const char *const calls[] = { "dm_db_stats_histogram", "dm_exec_sql_text", "dm_exec_input_buffer", "dm_exec_query_plan*", "dm_exec_text_query_plan", "dm_exec_query_statistics_xml",
        "dm_exec_cursors", "fn_get_sql", "fn_dblog*", "fn_full_dblog", "fn_dump_dblog*", "fn_xe_*", "fn_trace_gettable", "fn_get_audit_file*", NULL };
    static const char *const checks[] = { "show_statistics", "page", "inputbuffer", "outputbuffer", "log", "ind", NULL };
    static const char *const rights[] = { "grant", "deny", "revoke", NULL };
    const Token *one = &t[i], *next = one + 1;
    char plain[256];
    size_t n = is_name(one) ? tsql_plain(one->p, one->n, plain, sizeof plain) : 0;
    if (n && (named(plain, n, shows) || (sign(next, '(') && named(plain, n, calls)))) return true;
    // Rows as one text have no columns that could be left out.
    if (is(one, "for") && (is(next, "json") || is(next, "xml"))) return true;
    if (is(one, "dbcc") && any(next, checks)) return true;
    if (is(one, "cursor")) return true;
    if (!is(one, "exec") && !is(one, "execute")) return false;
    // GRANT EXECUTE runs nothing.
    if (any(one - 1, rights) || sign(one - 1, ',')) return false;
    return !harmless(next);
}

// Whether rows are put in order, or into groups, by the number of a column.
static bool by_number(const Token *t, size_t n, char engine) {
    static const char *const ends[] = { "limit", "offset", "fetch", "for", "union", "intersect", "except", "having", "window", "rows", "range", "groups", "settings", "format", "into", "option", NULL };
    for (size_t k = 2; k < n; k++) {
        if (!is(&t[k], "by") && !(is(&t[k], "on") && is(&t[k - 1], "distinct"))) continue;
        size_t deep = 0;
        bool item = true;
        for (size_t i = k + 1; i < n; i++) {
            if (sign(&t[i], '(')) { deep++; continue; }
            if (sign(&t[i], ')')) { if (!deep) break; deep--; continue; }
            if (!deep && (sign(&t[i], ';') || any(&t[i], ends))) break;
            if (sign(&t[i], ',') && (!deep || is(&t[k], "on"))) { item = true; continue; }
            if (item && (sign(&t[i], '+') || sign(&t[i], '-'))) continue;
            if (item && (t[i].kind == NUMBER || ((engine == 'c' || engine == 'd') && is(&t[i], "all")))) return true;
            item = false;
        }
    }
    return false;
}

// Whether the star at `i` multiplies. Otherwise it stands for every column.
static bool times(const Token *t, size_t i) {
    static const char *const before[] = { "select", "distinct", "all", "returning", "output", "percent", "ties", "union", "by", "and", "or", "not", "then", "else", "when", "case", "in", "like", "between", "as", NULL };
    static const char *const after[] = { "from", "into", "except", "exclude", "replace", "rename", "apply", "where", "limit", "order", "union", "intersect", "minus", "group", "having", "offset", "fetch",
        "for", "option", "window", "qualify", "settings", "format", "array", "final", "prewhere", "using", "on", NULL };
    const Token *a = &t[i - 1], *b = &t[i + 1];
    bool left = a->kind == NUMBER || a->kind == TEXT || (a->n && a->kind == SIGN && strchr(")]}?", *a->p)) || (is_name(a) && !any(a, before));
    bool right = b->kind == NUMBER || b->kind == TEXT || (b->n && b->kind == SIGN && strchr("(-+@$:?[{~", *b->p)) || (is_name(b) && !any(b, after));
    // ~* compares in PostgreSQL.
    return (left && right) || (sign(a, '~') && right);
}

// Whether what is called `i` holds single values and never whole rows. It stands behind the bracket of a query or a function.
static bool plain_rows(const Token *t, size_t i) {
    static const char *const single[] = { "generate_series", "generate_subscripts", "unnest", "string_to_table", "regexp_split_to_table", "json_*", "jsonb_*", "pg_*", NULL };
    size_t at = is(&t[i - 1], "as") ? i - 2 : i - 1, deep = 0;
    if (at >= 2 && is(&t[at], "ordinality") && is(&t[at - 1], "with")) at -= 2;
    if (!sign(&t[at], ')')) return false;
    for (; at > 1; at--) {
        if (sign(&t[at], ')')) deep++;
        else if (sign(&t[at], '(') && --deep == 0) break;
    }
    // A query in brackets has nothing hidden, or it was refused itself.
    if (is(&t[at + 1], "select") || is(&t[at + 1], "with") || is(&t[at + 1], "values")) return true;
    return is_name(&t[at - 1]) && named(t[at - 1].p, t[at - 1].n, single);
}

// Also behind a dot, where a word is no word of the language.
static bool called(const Token *t, const char *name) { return is_name(t) && t->n == strlen(name) && !strncasecmp(t->p, name, t->n); }

// What only Trino has. The smallest and largest value of each column stand in its statistics and beside its files,
// some functions take a whole query as a text, and a pattern gives its columns names of its own.
static bool trino_tells(const char *own, const Token *t, size_t n, size_t first) {
    if (is(&t[first], "show") && is(&t[first + 1], "stats")) return true;
    for (size_t i = first; i < n; i++) {
        const Token *one = &t[i], *next = &t[i + 1];
        if (one->kind == QUOTED) {
            const char *sign_at = memchr(one->p, '$', one->n);
            if (!sign_at) continue;
            size_t left = one->n - (size_t)(sign_at + 1 - one->p);
            // Only these say nothing about values. A partition is named after them, and so is the folder of a file.
            if (sign_at == one->p || !one_of(sign_at + 1, left, (const char *const[]){ "snapshots", "refs", "history", "metadata_log_entries", "properties", "data", NULL })) return true;
        }
        if (one->kind == TEXT && one->n > 6 && (!strncasecmp(one->p, "lax", 3) || !strncasecmp(one->p, "strict", 6)) && hidden_path(own, one, 'r')) return true;
        if (is(one, "match_recognize")) return true;
        if (called(one, "runtime") && sign(next, '.') && called(&t[i + 2], "queries")) return true;
        if (is(one, "element_at") && sign(next, '(')) for (size_t k = i + 2, deep = 1; k < n && deep; k++) {
            if (sign(&t[k], '(')) deep++; else if (sign(&t[k], ')')) deep--; else if (t[k].kind == TEXT && hidden_here(own, t[k].p, t[k].n, 'r')) return true;
        }
        // `table(shop.system.query(query => '…'))`
        if (is(one, "table") && sign(next, '(')) {
            size_t k = i + 2;
            while (is_name(&t[k]) && sign(&t[k + 1], '.')) k += 2;
            if (is_name(&t[k]) && sign(&t[k + 1], '(') && !one_of(t[k].p, t[k].n, (const char *const[]){ "sequence", "exclude_columns", "table_changes", NULL })) return true;
            // `table(…) as u(a, b)` gives the columns other names.
            size_t deep = 0;
            for (k = i + 1; k < n; k++) { if (sign(&t[k], '(')) deep++; else if (sign(&t[k], ')') && !--deep) break; }
            if (k < n && is(&t[k + 1], "as")) k++;
            if (k + 1 < n && is_name(&t[k + 1]) && sign(&t[k + 2], '(')) return true;
        }
    }
    return false;
}

// What only DuckDB has. It summarizes every column of a table, runs a text as a query, keeps the smallest and largest value of
// each block, and writes files that forget where a value came from.
static bool duck_tells(const char *own, const Token *t, size_t n, size_t first) {
    static const char *const shows[] = { "query", "json_execute_serialized_sql", "from_substrait*", "postgres_query", "mysql_query", "sqlite_query", "odbc_query", "pragma_storage_info", "storage_info",
        "parquet_metadata", "parquet_bloom_probe", "struct_extract_at", "struct_values", "duckdb_logs*", "duckdb_prepared_statements", "duckdb_variables", "duckdb_live_query_metrics", NULL };
    static const char *const keyed[] = { "struct_*", "array_extract", "list_extract", "list_element", "element_at", "map_*", NULL };
    if (is(&t[first], "copy") || is(&t[first], "export")) return true;
    for (size_t i = first; i < n; i++) {
        const Token *one = &t[i], *next = &t[i + 1];
        if (is(one, "summarize") || (is(one, "on") && sign(next, '*'))) return true;
        if (is(one, "create")) for (size_t k = i + 1; k < i + 5 && k < n; k++) if (is(&t[k], "macro")) return true;
        if (!is_name(one)) continue;
        if (one->n >= 9 && !strncasecmp(one->p, "fts_main_", 9)) return true;
        if (sign(next, '(') && named(one->p, one->n, shows)) return true;
        // Some of them are views as well, and a pragma needs no brackets.
        if (one->n != 5 && named(one->p, one->n, shows)) return true;
        if (sign(next, '(') && named(one->p, one->n, keyed)) for (size_t k = i + 2, deep = 1; k < n && deep; k++) {
            if (sign(&t[k], '(')) deep++; else if (sign(&t[k], ')')) deep--; else if (t[k].kind == TEXT && hidden_here(own, t[k].p, t[k].n, 'd')) return true;
        }
    }
    return false;
}

static bool among(const Token *t, const size_t *rows, size_t count, const Token *one) {
    for (size_t k = 0; k < count; k++) if (t[rows[k]].n == one->n && strncasecmp(t[rows[k]].p, one->p, one->n) == 0) return true;
    return false;
}

static const char *tells(const char *own, const char *sql, char engine, bool other) {
    static const char *const starts[] = { "select", "distinct", "all", "returning", "output", NULL };
    static const char *const elsewhere[] = { "where", "on", "having", "order", "group", "limit", "window", "using", "qualify", "prewhere", "offset", "fetch", "values", "sample", NULL };
    static const char *const sets[] = { "union", "intersect", "except", "minus", NULL };
    static const char *const bodies[] = { "function", "procedure", "trigger", "view", "rule", "event", "package", "policy", "dictionary", "statistics", NULL };
    // What keeps the statements of others, or pieces of the values.
    static const char *const sources[] = { "pg_stats", "pg_statistic", "pg_stats_ext", "pg_stats_ext_exprs", "pg_statistic_ext_data", "pg_stat_activity",
        "pg_stat_statements", "pg_stat_monitor", "pg_prepared_statements", "pg_cursors", "column_statistics", "column_stats", "processlist", "x$processlist", "x$session", "processes",
        "query_log*", "query_thread_log*", "query_views_log*", "text_log*", "query_cache", "asynchronous_insert*", "opentelemetry_span_log*",
        "general_log", "slow_log", "innodb_trx", "innodb_locks", "data_locks", "prepared_statements_instances", "user_variables_by_thread", "processlist_info", "events_statements_*",
        "sqlite_stat3", "sqlite_stat4", "sqlite_dbpage", "sqlite_stmt", NULL };
    static const char *const calls[] = { "table_to_xml*", "schema_to_xml*", "database_to_xml*", "cursor_to_xml*", "query_to_xml*", "dictget*", "columns", "mergetree*", "untuple", "currentof",
        "ts_stat", "ts_rewrite", "crosstab*", "connectby", "xpath_table", "pg_stat_get_activity", "pg_stat_get_backend_activity", "pg_logical_slot_*", "get_raw_page*", "heap_page_item*", "bt_page_*",
        "brin_page_*", "gin_*page_*", "gist_page_*", "hash_page_*", "tuple_data_split", "fsm_page_contents", NULL };
    static const char *const moves[] = { "rename", "change", "using", "update", "select", NULL };
    // Behind these, up to the next column, stands how a column is worked out.
    static const char *const works[] = { "as", "default", "materialized", "alias", "ephemeral", NULL };

    size_t n = 0;
    bool odd = false;
    Token *t = split(sql, engine, other, &n, &odd);
    const char *why = odd ? SHOW_FIRST : NULL;
    if (n == 1) { free(t); return why; }

    size_t first = 1, opens = 0;
    // The way in front of a statement to ask SQL Server for its plan.
    if (engine == 't' && is(&t[1], "set")) {
        size_t at = is(&t[2], "showplan_xml") ? 3 : is(&t[2], "statistics") && is(&t[3], "xml") ? 4 : 0;
        if (at && is(&t[at], "on") && sign(&t[at + 1], ';')) first = at + 2;
    }
    while (first < n && sign(&t[first], '(')) { first++; opens++; }
    // Whatever stands behind `explain` is what counts.
    if (engine != 't' && (is(&t[first], "explain") || is(&t[first], "describe") || is(&t[first], "desc"))) {
        static const char *const reads[] = { "select", "with", "table", "values", "insert", "replace", "update", "delete", "create", "alter", NULL };
        static const char *const duck_reads[] = { "from", "pivot", "unpivot", "summarize", "copy", "merge", NULL };
        // MySQL explains with these as well, and otherwise they tell about a table.
        static const char *const asked[] = { "select", "with", "insert", "replace", "update", "delete", NULL };
        size_t at = first + 1;
        while (at < n && !any(&t[at], is(&t[first], "explain") ? reads : asked) && !(engine == 'd' && any(&t[at], duck_reads))) at++;
        if (at < n) {
            first = at;
            for (opens = 0; sign(&t[at - 1], '('); at--) opens++;
        }
    }
    // A name alone runs a procedure of SQL Server.
    static const char *const ends_work[] = { "commit", "rollback", "save", NULL };
    if (engine == 't' && first < n && is_name(&t[first]) && (t[first].kind == QUOTED || (!starts_tsql(t[first].p, t[first].n) && !any(&t[first], ends_work))) && !sign(&t[first + 1], ':') && !harmless(&t[first])) why = SHOW_FIRST;
    bool selects = false;
    for (size_t i = 1; i < n; i++) if (is(&t[i], "select")) selects = true;
    bool inserts = is(&t[first], "insert") || is(&t[first], "replace"), updates = is(&t[first], "update");
    bool makes = is(&t[first], "create"), alters = is(&t[first], "alter");
    // Another statement can follow, in SQL Server without any sign between them.
    for (size_t i = first + 1; i < n; i++) {
        if (engine != 't' && !sign(&t[i - 1], ';')) continue;
        if (is(&t[i], "create")) makes = true;
        if (is(&t[i], "alter")) alters = true;
    }
    bool reads = is(&t[first], "select") || is(&t[first], "with") || is(&t[first], "table") || is(&t[first], "values");
    // What `with a as (…)` stands in front of can be a change as well.
    if (is(&t[first], "with")) for (size_t i = first + 1, deep = 0; i < n; i++) {
        static const char *const asks[] = { "select", "from", "table", "values", NULL };
        if (sign(&t[i], '(')) deep++;
        else if (sign(&t[i], ')') && deep) deep--;
        else if (deep) continue;
        else if (any(&t[i], asks)) break;
        else if (is(&t[i], "insert") || is(&t[i], "update") || is(&t[i], "merge") || is(&t[i], "delete")) { reads = false; inserts = is(&t[i], "insert"); updates = is(&t[i], "update"); break; }
    }
    // SQL Server takes another statement right behind SET, and a variable can keep what a SELECT finds.
    bool sets_one = is(&t[first], "set") && engine != 't' && !selects;
    bool looks = is(&t[first], "show") || is(&t[first], "describe") || is(&t[first], "desc") || is(&t[first], "pragma") || sets_one || is(&t[first], "explain");
    bool joined = false, moved = false, renames = false, outs = false;
    bool kind_only = makes && (is(&t[first + 1], "type") || is(&t[first + 1], "domain"));
    for (size_t i = 1, deep = 0; i < n && !why; i++) {
        if (sign(&t[i], '(')) deep++;
        else if (sign(&t[i], ')')) { if (deep) deep--; }
        else if (any(&t[i], sets) && !sign(&t[i - 1], '*')) joined = true;
        // What a change gives back can go into columns with other names.
        if (engine == 't' && is(&t[i], "output")) outs = true;
        if (outs && is(&t[i], "into")) joined = true;
        if (any(&t[i], moves)) moved = true;
        if (engine == 't' && tells_here(t, i)) why = SHOW_FIRST;
        if (engine == 't' && is_name(&t[i]) && one_of(t[i].p, t[i].n, (const char *const[]){ "sp_rename", NULL })) renames = true;
        if (engine == 'm') {
            // MySQL says there what a statement became, with values that it already looked up.
            if (looks && is(&t[i], "warnings")) why = SHOW_FIRST;
            // A variable or a file forgets where a value came from.
            if (is(&t[i], "into") && (sign(&t[i + 1], '@') || is(&t[i + 1], "outfile") || is(&t[i + 1], "dumpfile"))) why = SHOW_FIRST;
            // A block has variables of its own.
            if (is(&t[i], "not") && is(&t[i + 1], "atomic")) why = SHOW_FIRST;
            // The last deadlock with its statements, and the threads with what they run.
            if (is(&t[i], "engine") && is(&t[i + 2], "status")) why = SHOW_FIRST;
            static const char *const inside[] = { "performance_schema", "mysql", "sys", NULL }, *const others[] = { "threads", "session", NULL };
            if (i >= 3 && sign(&t[i - 1], '.') && is_name(&t[i]) && one_of(t[i].p, t[i].n, others) && is_name(&t[i - 2]) && one_of(t[i - 2].p, t[i - 2].n, inside)) why = SHOW_FIRST;
            if (i == first && is(&t[i], "use") && is_name(&t[i + 1]) && one_of(t[i + 1].p, t[i + 1].n, inside)) why = SHOW_FIRST;
        }
        // Another name for what is renamed.
        if (renames && t[i].kind == WORD && *t[i].p == '@' && !sign(&t[i + 1], '=')) why = SHOW_FIRST;
        if (is(&t[i], "natural")) why = SHOW_FIRST;
        if (is_name(&t[i]) && named(t[i].p, t[i].n, sources)) why = SHOW_FIRST;
        if (is_name(&t[i]) && sign(&t[i + 1], '(') && named(t[i].p, t[i].n, calls)) why = SHOW_FIRST;
        // What is made here could be asked later.
        if (makes && i < first + 6 && any(&t[i], bodies)) why = SHOW_FIRST;
    }
    // Rows as one text have no columns that could be left out.
    if (engine == 'r' && !why && trino_tells(own, t, n, first)) why = SHOW_FIRST;
    if (engine == 'd' && !why && duck_tells(own, t, n, first)) why = SHOW_FIRST;
    // Stopping a query is all that this one does.
    bool stops = engine == 'r' && first + 5 < n && is(&t[first], "call") && called(&t[first + 1], "system") && called(&t[first + 3], "runtime") && called(&t[first + 5], "kill_query");
    if (engine == 'c') for (size_t i = 2; i + 1 < n && !why; i++) if (is(&t[i], "format") && is_name(&t[i + 1]) && (i + 2 == n || sign(&t[i + 2], ';') || is(&t[i + 2], "settings"))) why = SHOW_FIRST;
    if (is(&t[first], "do") || is(&t[first], "prepare") || is(&t[first], "execute") || (is(&t[first], "call") && !stops) || is(&t[first], "handler") || is(&t[first], "declare")) why = SHOW_FIRST;
    // MariaDB runs these without a procedure around them, also with a label in front. The rest is what others ran, with its values.
    static const char *const blocks[] = { "if", "case", "while", "for", "loop", "repeat", NULL };
    if (engine == 'm' && first + 1 < n && (any(&t[first], blocks) || sign(&t[first + 1], ':'))) why = SHOW_FIRST;
    if (engine == 'm' && first + 1 < n && is(&t[first], "show") && (is(&t[first + 1], "explain") || is(&t[first + 1], "analyze") || is(&t[first + 1], "binlog") || is(&t[first + 1], "relaylog"))) why = SHOW_FIRST;

    uint8_t *state = calloc(n + 2, 1);
    // Whether a SELECT began there that has no FROM yet.
    uint8_t *listing = calloc(n + 2, 1);
    // The names in `from`, which stand for whole rows in PostgreSQL.
    size_t *rows = malloc((n + 2) * sizeof *rows), row_count = 0;
    size_t *opened = calloc(n + 2, sizeof *opened);
    uint8_t *place = calloc(n + 2, 1);
    // Whether it stands in a list such as [1, email], and whether it is the table that INTO makes.
    uint8_t *boxed = calloc(n + 2, 1), *target = calloc(n + 2, 1);
    // Where the statement began that it stands in.
    size_t *part = calloc(n + 2, sizeof *part);
    if (!state || !listing || !rows || !opened || !place || !boxed || !target || !part) abort();
    for (size_t i = 1; i < n; i++) part[i] = sign(&t[i], ';') ? i : part[i - 1];
    size_t deep = 0, boxes = 0;
    for (size_t i = 1; i < n; i++) {
        const Token *one = &t[i], *last = &t[i - 1];
        if (sign(one, '(')) {
            // Tables that are joined in brackets.
            bool tables = state[deep] == FROM && (is(last, "from") || is(last, "join") || sign(last, ',') || sign(last, '('));
            state[++deep] = tables ? FROM : ARGS;
            listing[deep] = 0;
            opened[deep] = i; place[i] = ARGS; continue;
        }
        if (sign(one, ')')) { if (deep) deep--; continue; }
        if (sign(one, '[') || sign(one, '{')) boxes++;
        else if ((sign(one, ']') || sign(one, '}')) && boxes) boxes--;
        boxed[i] = boxes != 0;
        if (sign(last, '.')) { place[i] = state[deep]; continue; }
        // The next statement begins.
        static const char *const begins[] = { "create", "alter", "insert", "update", "delete", "merge", "drop", "exec", "execute", "declare", NULL };
        if ((sign(one, ';') && !deep) || (engine == 't' && any(one, begins))) { state[deep] = OTHER; listing[deep] = 0; }
        // `a is distinct from b`
        bool compares = is(one, "from") && is(last, "distinct") && (is(&t[i - 2], "is") || (is(&t[i - 2], "not") && is(&t[i - 3], "is")));
        // PostgreSQL and MySQL have TABLE users for SELECT * FROM users.
        static const char *const goes_on[] = { "union", "intersect", "except", "all", "distinct", "as", NULL };
        if ((engine == 'p' || engine == 'm' || engine == 'r' || engine == 'd') && is(one, "table") && i > first && !listing[deep] && is_name(&t[i + 1])
            && (sign(last, '(') || sign(last, ')') || any(last, goes_on) || (inserts && is_name(last) && !is(last, "into")))) why = SHOW_FIRST;
        // ClickHouse and DuckDB take FROM users for SELECT * FROM users, unless SELECT comes behind it.
        if (engine == 'd' && is(one, "from") && inserts && i > first && !listing[deep] && is_name(last)) why = SHOW_FIRST;
        if ((engine == 'c' || engine == 'd') && is(one, "from") && (i == first || sign(last, '(') || sign(last, ')') || any(last, goes_on)) && (state[deep] != LIST)) {
            size_t k = i, inner_deep = 0;
            for (; k < n; k++) {
                if (sign(&t[k], '(')) inner_deep++;
                else if (sign(&t[k], ')') && !inner_deep--) break;
                else if (!inner_deep && (sign(&t[k], ';') || any(&t[k], sets) || is(&t[k], "select"))) break;
            }
            if ((k >= n || !is(&t[k], "select")) && (deep > opens || joined || (engine == 'd' && i != first && !reads) || by_number(t, n, engine))) why = SHOW_FIRST;
        }
        if (is(one, "select") || is(one, "returning") || (engine == 't' && is(one, "output"))) { state[deep] = LIST; listing[deep] = 1; }
        else if (is(one, "from") && !compares && state[deep] != ARGS) { state[deep] = FROM; listing[deep] = 0; }
        // Before FROM these are only what a column is called.
        else if ((is(one, "join") || is(one, "table")) && listing[deep]) {}
        // The columns that ClickHouse unfolds.
        else if (is(one, "join") && is(last, "array")) state[deep] = OTHER;
        else if (is(one, "into") && listing[deep]) {
            static const char *const words[] = { "temporary", "temp", "unlogged", "table", NULL };
            size_t k = i + 1;
            while (any(&t[k], words)) k++;
            while (is_name(&t[k]) && sign(&t[k + 1], '.')) k += 2;
            if (is_name(&t[k])) target[k] = 1;
        }
        else if (is(one, "join") || is(one, "into") || (is(one, "update") && i == first) || is(one, "table")) state[deep] = FROM;
        else if (is(one, "set") && updates) state[deep] = SET;
        else if (any(one, sets) && !sign(last, '*')) { state[deep] = OTHER; listing[deep] = 0; }
        else if (any(one, elsewhere) && !(is(one, "on") && is(last, "distinct"))) state[deep] = OTHER;
        place[i] = state[deep];
        // A name, or what it is called here.
        if (state[deep] == FROM && is_name(one) && !sign(&t[i + 1], '.') && !is(one, "from") && !is(one, "join") && !is(one, "as")
            // What a function or a query in parentheses gives holds nothing hidden, or it was refused itself.
            && !((sign(last, ')') || (is(last, "as") && sign(&t[i - 2], ')'))) && plain_rows(t, i))) rows[row_count++] = i;
    }
    for (size_t i = 1; i < n; i++) if (place[i] == FROM && sign(&t[i - 1], '.') && is_name(&t[i]) && !sign(&t[i + 1], '.')) rows[row_count++] = i;

    bool numbers = by_number(t, n, engine);
    if (is(&t[first], "table") && (joined || numbers)) why = SHOW_FIRST;
    // Up to where a column is worked out, and how deep that began.
    bool working = false;
    size_t work_deep = 0;
    deep = 0;
    for (size_t i = 1; i < n && !why; i++) {
        const Token *one = &t[i], *next = &t[i + 1];
        if (sign(one, '(')) { opened[++deep] = i; continue; }
        if (sign(one, ')')) { if (deep) deep--; if (deep < work_deep) working = false; continue; }
        if (sign(one, ',') && deep <= work_deep) working = false;
        if (sign(one, ';')) working = false;
        if ((makes || alters) && !kind_only && any(one, works) && !working) { working = true; work_deep = deep; }
        // `(select …)` alone in parentheses is no deeper.
        bool top = deep <= opens;
        const Token *call = deep && opened[deep] > 1 ? &t[opened[deep] - 1] : &t[0];

        if (sign(one, '*')) {
            const Token *before = &t[i - 1];
            if (times(t, i)) continue;
            if (sign(before, '(') && (is(call, "count") || (engine == 't' && is(call, "count_big")))) continue;
            bool ends = last_one(next) || sign(next, ',') || sign(next, ';') || sign(next, ')') || is(next, "from") || is(next, "except") || is(next, "exclude");
            if (!top || !ends || joined || !reads || place[i] != LIST || boxed[i] || numbers) why = SHOW_FIRST;
            continue;
        }
        // A key in JSON, or in a tuple. MySQL takes double quotes around it as well.
        if (one->kind == TEXT || one->kind == QUOTED) {
            const Token *before = &t[i - 1];
            static const char *const asks[] = { "value", "query", "exist", "nodes", "modify", NULL };
            bool json = is_name(call) && (one_of(call->p, call->n, (const char *const[]){ "tupleelement", "getsubcolumn", NULL }));
            bool xml = engine == 't' && (renames || (is_name(call) && one_of(call->p, call->n, asks)));
            for (size_t k = 0; is_name(call) && k + 4 <= call->n; k++) if (strncasecmp(call->p + k, "json", 4) == 0) json = true;
            if ((sign(before, '>') || (sign(before, '[') && one->kind == TEXT) || sign(before, '?') || json || xml || (one->n && *one->p == '$')) && hidden_path(own, one, engine)) why = SHOW_FIRST;
            if (one->kind == TEXT) continue;
        }
        if (!is_name(one)) continue;
        size_t from = i;
        while (from >= 2 && sign(&t[from - 1], '.') && is_name(&t[from - 2])) from -= 2;
        const Token *before = &t[from - 1];
        bool begins = sign(before, ',') || any(before, starts);
        if (place[i] == FROM && is_name(one) && sign(next, '(') && (is(before, "as") || (is_name(before) && !is(before, "from") && !is(before, "join") && !is(before, "lateral") && !is(before, "into") && !is(before, "table") && !is(before, "exists")))) {
            // A list of new names for the columns, or an index hint.
            if (!inserts && !makes && !alters && !counts_up(t, i)) why = SHOW_FIRST;
            continue;
        }
        // `with a as (`
        bool queried = is(next, "as") && (sign(&t[i + 2], '(') || (is(&t[i + 2], "materialized") && sign(&t[i + 3], '(')) || (is(&t[i + 2], "not") && is(&t[i + 3], "materialized")));
        if (engine == 'd' && place[i] != FROM && sign(next, '.')) {
            // `email.upper()`, and a part of a hidden column under a name of its own. Before a table's own column it is only the table.
            bool table = among(t, rows, row_count, one) && (from == i || !among(t, rows, row_count, &t[i - 2]));
            if ((table && is_name(&t[i + 2]) && sign(&t[i + 3], '(')) || (!table && hidden_here(own, one->p, one->n, engine))) why = SHOW_FIRST;
        }
        // `main.users` is a whole row, too.
        if (engine == 'd' && place[i] != FROM && from != i && !sign(next, '.') && !sign(next, '(') && !among(t, rows, row_count, &t[i - 2]) && among(t, rows, row_count, one)) why = SHOW_FIRST;
        if ((engine == 'p' || engine == 'd') && from == i && place[i] != FROM && !sign(next, '.') && !sign(next, '(') && !is(before, "as") && !queried && !(updates && place[i] == SET && sign(next, '=')))
            for (size_t k = 0; k < row_count; k++)
                if (rows[k] != i && part[rows[k]] == part[i] && t[rows[k]].n == one->n && strncasecmp(t[rows[k]].p, one->p, one->n) == 0) why = SHOW_FIRST;
        if (why || sign(next, '.') || !hidden_here(own, one->p, one->n, engine)) continue;
        // What the answer calls it could then not be told from any other column.
        if (!hidden_name(own, one->p, one->n)) { why = SHOW_FIRST; continue; }
        // The name of a table, or of a column that is only named.
        if (looks) continue;
        if ((makes || alters) && !(is(before, "as") && place[i] == LIST)) { if (selects || moved || working) why = SHOW_FIRST; continue; }
        if (is(before, "as") || target[i]) continue;
        if (place[i] == FROM && (is(before, "from") || is(before, "join") || is(before, "into") || is(before, "table") || is(before, "update") || is(before, "only") || is(before, "exists") || sign(before, ','))) continue;
        if (place[i] == FROM && is_name(before)) continue;
        if (inserts && !selects && place[i] != LIST && !sign(next, '=')) { if (deep == 1 && sign(before, ',')) continue; if (deep == 1 && sign(before, '(')) continue; }
        if (updates && place[i] == SET && (sign(before, ',') || is(before, "set")) && sign(next, '=')) continue;
        bool ends = last_one(next) || sign(next, ',') || sign(next, ';') || sign(next, ')') || is(next, "from") || is(next, "into") || (outs && (is(next, "values") || is(next, "where")));
        const Token *called = is(next, "as") ? &t[i + 2] : next;
        bool renamed = !ends && !(is_name(called) && hidden_name(own, called->p, called->n));
        // The order of the rows tells something as well.
        if (!top || place[i] != LIST || !begins || renamed || joined || boxed[i] || numbers || (inserts && selects)) why = SHOW_FIRST;
    }
    free(state); free(listing); free(rows); free(opened); free(place); free(boxed); free(target); free(part); free(t);
    return why;
}

// Only Convex takes a call among those that speak like SQLite.
static bool is_call(const char *sql, char engine) {
    const char *p = over_space(sql, engine);
    return engine == 's' && !strncasecmp(p, "call", 4) && !inner(p[4]);
}

const char *gives_away(const char *own, const char *sql, char engine) {
    if (is_call(sql, engine)) return "Personal data is hidden here, and a function may give back any of it. Show the data first.";
    // MySQL runs what stands in these comments, or does not, depending on its version.
    if (engine == 'm' && (strstr(sql, "/*!") || strstr(sql, "/*M!"))) return SHOW_FIRST;
    const char *why = tells(own, sql, engine, false);
    if (!why && (engine == 'm' || engine == 'p') && strchr(sql, '\\')) why = tells(own, sql, engine, true);
    return why;
}
