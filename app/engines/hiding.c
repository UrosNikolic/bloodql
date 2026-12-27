#include "hiding.h"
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
    for (const char *p = own; p && *p; ) {
        const char *end = p + strcspn(p, "\n");
        if (end > p + 1 && matches(p + 1, (size_t)(end - p) - 1, name, n)) return *p == '+';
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

// The same for a name in a statement. SQL Server finds a column by more than one spelling of its name.
static bool hidden_here(const char *own, const char *name, size_t n, char engine) {
    char plain[256];
    if (hidden_name(own, name, n)) return true;
    return engine == 't' && (n = tsql_plain(name, n, plain, sizeof plain)) && hidden_name(own, plain, n);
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
    if (!plain) return is_iban(p, n);
    if (p[0] == '+') return d >= 8 && d <= 15;
    if (p[0] == '(') return d >= 9 && d <= 11;
    if (n == 11 && p[3] == '-' && p[6] == '-' && d == 9) return true;
    // 415-555-0132
    if (n == 12 && d == 10 && p[3] == p[7] && (p[3] == '-' || p[3] == '.')) return true;
    return is_card(digits, d);
}

// ---- Statements ----

enum { WORD, QUOTED, TEXT, NUMBER, SIGN };
typedef struct { const char *p; size_t n; uint8_t kind; } Token;
enum { OTHER, LIST, FROM, SET, ARGS };

static bool is(const Token *t, const char *w) { return t->kind == WORD && t->n == strlen(w) && strncasecmp(t->p, w, t->n) == 0; }
static bool sign(const Token *t, char c) { return t->kind == SIGN && *t->p == c; }
static bool is_name(const Token *t) { return t->kind == WORD || t->kind == QUOTED; }
static bool any(const Token *t, const char *const *list) { return t->kind == WORD && one_of(t->p, t->n, list); }

static const char *const SHOW_FIRST = "Personal data is hidden here, and this could give some of it away. Show it first, or leave those columns out.";

// Splits a statement. The list ends with an empty sign, and begins with one as well.
static Token *split(const char *sql, char engine, size_t *count, bool *odd) {
    size_t cap = 64, n = 1;
    Token *t = malloc(cap * sizeof *t);
    if (!t) abort();
    t[0] = (Token){ "", 0, SIGN };
    Piece one;
    while (engine == 't' && tsql_next(&sql, &one)) {
        if (n + 2 > cap) { cap *= 2; t = realloc(t, cap * sizeof *t); if (!t) abort(); }
        if (one.kind == '?') *odd = true;
        t[n++] = (Token){ one.from, one.len, one.kind == 'w' ? WORD : one.kind == 'n' ? QUOTED : one.kind == 's' ? TEXT : one.kind == '0' ? NUMBER : SIGN };
    }
    for (const char *p = over_space(sql, engine); *p; p = over_space(p, engine)) {
        if (n + 2 > cap) { cap *= 2; t = realloc(t, cap * sizeof *t); if (!t) abort(); }
        const char *from = p;
        uint8_t kind = SIGN;
        size_t cut = 0;
        if (*p == '\'') { p = over_quote(p, engine == 'm' || engine == 'c'); kind = TEXT; cut = 1; }
        else if (*p == '"' || (*p == '`' && engine != 'p')) { p = over_quote(p, engine == 'c' || (engine == 'm' && *p == '"')); kind = QUOTED; cut = 1; }
        else if (*p == '[' && engine == 's') { while (*p && *p != ']') p++; if (*p) p++; kind = QUOTED; cut = 1; }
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
            if (engine == 'p' && w == 1 && *p == '\'' && strchr("eEbBxXnN", *from)) { p = over_quote(p, *from == 'e' || *from == 'E'); kind = TEXT; }
            // Names and texts written in codes can say anything.
            if (engine == 'p' && w == 1 && (*from == 'u' || *from == 'U') && *p == '&') *odd = true;
        } else if (isdigit((unsigned char)*p)) { while (inner(*p) || *p == '.') p++; kind = NUMBER; }
        else p++;
        size_t len = (size_t)(p - from);
        if (cut && len >= 2) { from++; len -= 2; if (kind == QUOTED && engine == 'c' && memchr(from, '\\', len)) *odd = true; }
        t[n++] = (Token){ from, len, kind };
    }
    t[n] = (Token){ "", 0, SIGN };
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

// What SQL Server alone has that tells the values of a column, or the statements of others.
static bool tells_here(const Token *t, size_t i) {
    static const char *const shows[] = { "query_store_query_text", "query_store_plan", "dm_tran_version_store", "dm_xe_session_targets", "dm_xe_database_session_targets", NULL };
    static const char *const calls[] = { "dm_db_stats_histogram", "dm_exec_sql_text", "dm_exec_input_buffer", "dm_exec_query_plan*", "dm_exec_text_query_plan", "dm_exec_query_statistics_xml",
        "dm_exec_cursors", "fn_get_sql", "fn_dblog*", "fn_full_dblog", "fn_dump_dblog*", "fn_xe_*", "fn_trace_gettable", "fn_get_audit_file*", NULL };
    static const char *const checks[] = { "show_statistics", "page", "inputbuffer", "outputbuffer", "log", "ind", NULL };
    // These run nothing that somebody wrote.
    static const char *const known[] = { "sp_rename", "sp_addextendedproperty", "sp_updateextendedproperty", "sp_dropextendedproperty", "sp_refreshview",
        "sp_refreshsqlmodule", "sp_updatestats", "sp_configure", NULL };
    static const char *const rights[] = { "grant", "deny", "revoke", NULL };
    const Token *one = &t[i], *next = one + 1;
    char plain[256];
    size_t n = is_name(one) ? tsql_plain(one->p, one->n, plain, sizeof plain) : 0;
    if (n && (one_of(plain, n, shows) || (sign(next, '(') && named(plain, n, calls)))) return true;
    // Rows as one text have no columns that could be left out.
    if (is(one, "for") && (is(next, "json") || is(next, "xml"))) return true;
    if (is(one, "dbcc") && any(next, checks)) return true;
    if (!is(one, "exec") && !is(one, "execute")) return false;
    // GRANT EXECUTE runs nothing.
    if (any(one - 1, rights) || sign(one - 1, ',')) return false;
    if (is(next, "sys") && sign(next + 1, '.')) next += 2;
    return !is_name(next) || !one_of(next->p, next->n, known) || sign(next + 1, '.');
}

const char *gives_away(const char *own, const char *sql, char engine) {
    static const char *const starts[] = { "select", "distinct", "all", "returning", NULL };
    static const char *const elsewhere[] = { "where", "on", "having", "order", "group", "limit", "window", "using", "qualify", "prewhere", "offset", "fetch", "values", "sample", NULL };
    static const char *const sets[] = { "union", "intersect", "except", "minus", NULL };
    static const char *const bodies[] = { "function", "procedure", "trigger", "view", "rule", "event", "policy", "dictionary", "statistics", NULL };
    static const char *const sources[] = { "pg_stats", "pg_statistic", "pg_stats_ext", "pg_stats_ext_exprs", "pg_statistic_ext_data", "pg_stat_activity",
        "pg_stat_statements", "column_statistics", "processlist", "query_log", "query_thread_log", "query_views_log", "text_log", "processes",
        "sqlite_stat3", "sqlite_stat4", "events_statements_history", "events_statements_history_long", "events_statements_current", NULL };
    static const char *const calls[] = { "table_to_xml*", "schema_to_xml*", "database_to_xml*", "cursor_to_xml*", "query_to_xml*", "dictget*", "columns", "mergetreeindex", "untuple", "currentof", NULL };
    static const char *const moves[] = { "rename", "change", "using", "update", "select", "generated", NULL };

    size_t n = 0;
    bool odd = false;
    Token *t = split(sql, engine, &n, &odd);
    const char *why = odd ? SHOW_FIRST : NULL;
    if (n == 1) { free(t); return NULL; }

    size_t first = 1, opens = 0;
    // The way in front of a statement to ask SQL Server for its plan.
    if (engine == 't' && is(&t[1], "set")) {
        size_t at = is(&t[2], "showplan_xml") ? 3 : is(&t[2], "statistics") && is(&t[3], "xml") ? 4 : 0;
        if (at && is(&t[at], "on") && sign(&t[at + 1], ';')) first = at + 2;
    }
    while (first < n && sign(&t[first], '(')) { first++; opens++; }
    // Whatever stands behind `explain` is what counts.
    if (engine != 't' && (is(&t[first], "explain") || is(&t[first], "describe") || is(&t[first], "desc"))) {
        static const char *const reads[] = { "select", "with", "table", "values", "insert", "update", "delete", "create", "alter", NULL };
        // MySQL explains with these as well, and otherwise they tell about a table.
        static const char *const asked[] = { "select", "with", "insert", "update", "delete", NULL };
        size_t at = first + 1;
        while (at < n && !any(&t[at], is(&t[first], "explain") ? reads : asked)) at++;
        if (at < n) {
            first = at;
            for (opens = 0; sign(&t[at - 1], '('); at--) opens++;
        }
    }
    bool selects = false;
    for (size_t i = 1; i < n; i++) if (is(&t[i], "select")) selects = true;
    bool inserts = is(&t[first], "insert") || is(&t[first], "replace"), updates = is(&t[first], "update");
    bool makes = is(&t[first], "create"), alters = is(&t[first], "alter");
    bool reads = is(&t[first], "select") || is(&t[first], "with") || is(&t[first], "table") || is(&t[first], "values");
    // SQL Server takes another statement right behind SET, and a variable can keep what a SELECT finds.
    bool sets_one = is(&t[first], "set") && engine != 't' && !selects;
    bool looks = is(&t[first], "show") || is(&t[first], "describe") || is(&t[first], "desc") || is(&t[first], "pragma") || sets_one || is(&t[first], "explain");
    bool joined = false, moved = false, renames = false;
    for (size_t i = 1, deep = 0; i < n && !why; i++) {
        if (sign(&t[i], '(')) deep++;
        else if (sign(&t[i], ')')) { if (deep) deep--; }
        else if (any(&t[i], sets) && !sign(&t[i - 1], '*') && !sign(&t[i - 1], '.')) joined = true;
        if (any(&t[i], moves)) moved = true;
        // A column of SQL Server that is worked out from others.
        if (engine == 't' && is(&t[i], "as") && sign(&t[i + 1], '(')) moved = true;
        if (engine == 't' && tells_here(t, i)) why = SHOW_FIRST;
        if (engine == 't' && is(&t[i], "sp_rename")) renames = true;
        // MySQL says there what a statement became, with values that it already looked up.
        if (engine == 'm' && looks && is(&t[i], "warnings")) why = SHOW_FIRST;
        if (is(&t[i], "natural")) why = SHOW_FIRST;
        if (is_name(&t[i]) && one_of(t[i].p, t[i].n, sources)) why = SHOW_FIRST;
        if (is_name(&t[i]) && sign(&t[i + 1], '(') && named(t[i].p, t[i].n, calls)) why = SHOW_FIRST;
        // What is made here could be asked later.
        if (makes && i < first + 6 && any(&t[i], bodies)) why = SHOW_FIRST;
    }
    // Rows as one text have no columns that could be left out.
    if (engine == 'c') for (size_t i = 2; i + 1 < n && !why; i++) if (is(&t[i], "format") && is_name(&t[i + 1]) && (i + 2 == n || sign(&t[i + 2], ';') || is(&t[i + 2], "settings"))) why = SHOW_FIRST;
    if (is(&t[first], "do") || is(&t[first], "prepare") || is(&t[first], "execute") || is(&t[first], "call") || is(&t[first], "handler") || is(&t[first], "declare")) why = SHOW_FIRST;

    uint8_t *state = calloc(n + 2, 1);
    // The names in `from`, which stand for whole rows in PostgreSQL.
    size_t *rows = malloc((n + 2) * sizeof *rows), row_count = 0;
    size_t *opened = calloc(n + 2, sizeof *opened);
    uint8_t *place = calloc(n + 2, 1);
    if (!state || !rows || !opened || !place) abort();
    size_t deep = 0;
    for (size_t i = 1; i < n; i++) {
        const Token *one = &t[i];
        if (sign(one, '(')) { deep++; state[deep] = ARGS; opened[deep] = i; place[i] = ARGS; continue; }
        if (sign(one, ')')) { if (deep) deep--; continue; }
        if (sign(&t[i - 1], '.')) { place[i] = state[deep]; continue; }
        if (is(one, "select") || is(one, "returning")) state[deep] = LIST;
        else if (is(one, "from") && (state[deep] == LIST || (state[deep] != ARGS && !is(&t[i - 1], "distinct")))) state[deep] = FROM;
        else if (is(one, "join") || is(one, "into") || (is(one, "update") && i == first) || is(one, "table")) state[deep] = FROM;
        else if (is(one, "set") && updates) state[deep] = SET;
        else if (any(one, elsewhere) || (any(one, sets) && !sign(&t[i - 1], '*'))) state[deep] = OTHER;
        place[i] = state[deep];
        // A name, or what it is called here.
        if (state[deep] == FROM && is_name(one) && !sign(&t[i + 1], '.') && !is(one, "from") && !is(one, "join") && !is(one, "as")
            // What a function or a query in parentheses gives holds nothing hidden, or it was refused itself.
            && !sign(&t[i - 1], ')') && !(is(&t[i - 1], "as") && sign(&t[i - 2], ')'))) rows[row_count++] = i;
    }
    for (size_t i = 1; i < n; i++) if (place[i] == FROM && sign(&t[i - 1], '.') && is_name(&t[i]) && !sign(&t[i + 1], '.')) rows[row_count++] = i;

    deep = 0;
    for (size_t i = 1; i < n && !why; i++) {
        const Token *one = &t[i], *next = &t[i + 1];
        if (sign(one, '(')) { opened[++deep] = i; continue; }
        if (sign(one, ')')) { if (deep) deep--; continue; }
        // `(select …)` alone in parentheses is no deeper.
        bool top = deep <= opens;
        const Token *call = deep && opened[deep] > 1 ? &t[opened[deep] - 1] : &t[0];

        if (sign(one, '*')) {
            const Token *before = &t[i - 1];
            // SQL Server has the number of rows between SELECT and the star. Nothing is ever multiplied with what comes here.
            bool alone = engine == 't' && (next->n == 0 || (next->kind == SIGN && strchr(",;)", *next->p)) || is(next, "from") || is(next, "into"));
            bool all = alone || any(before, starts) || sign(before, '.') || (sign(before, ',') && place[i] == LIST) || (sign(before, '(') && sign(next, ')'));
            if (!all) continue;
            if (sign(before, '(') && is(call, "count")) continue;
            bool ends = next->n == 0 || sign(next, ',') || sign(next, ';') || sign(next, ')') || is(next, "from") || is(next, "except") || is(next, "exclude");
            if (!top || !ends || joined || !reads || place[i] != LIST) why = SHOW_FIRST;
            continue;
        }
        if (one->kind == TEXT) {
            // A key in JSON.
            const Token *before = &t[i - 1];
            static const char *const asks[] = { "value", "query", "exist", "nodes", "modify", NULL };
            bool json = false, xml = engine == 't' && (renames || any(call, asks));
            for (size_t k = 0; is_name(call) && k + 4 <= call->n; k++) if (strncasecmp(call->p + k, "json", 4) == 0) json = true;
            if ((sign(before, '>') || sign(before, '[') || sign(before, '?') || json || xml || (one->n && *one->p == '$')) && hidden_path(own, one, engine)) why = SHOW_FIRST;
            continue;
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
        if (engine == 'p' && from == i && place[i] != FROM && !sign(next, '.') && !sign(next, '(') && !is(before, "as") && !queried && !(updates && place[i] == SET))
            for (size_t k = 0; k < row_count; k++)
                if (rows[k] != i && t[rows[k]].n == one->n && strncasecmp(t[rows[k]].p, one->p, one->n) == 0) why = SHOW_FIRST;
        if (why || sign(next, '.') || !hidden_here(own, one->p, one->n, engine)) continue;
        // What the answer calls it could then not be told from any other column.
        if (!hidden_name(own, one->p, one->n)) { why = SHOW_FIRST; continue; }
        // The name of a table, or of a column that is only named.
        if (looks || is(before, "as")) continue;
        if (makes || alters) { if (selects || moved) why = SHOW_FIRST; continue; }
        if (place[i] == FROM && (is(before, "from") || is(before, "join") || is(before, "into") || is(before, "table") || is(before, "update") || is(before, "only") || is(before, "exists") || sign(before, ','))) continue;
        if (place[i] == FROM && is_name(before)) continue;
        if (inserts && !selects && place[i] != LIST && !sign(next, '=')) { if (deep == 1 && sign(before, ',')) continue; if (deep == 1 && sign(before, '(')) continue; }
        if (updates && place[i] == SET && (sign(before, ',') || is(before, "set")) && sign(next, '=')) continue;
        bool ends = next->n == 0 || sign(next, ',') || sign(next, ';') || sign(next, ')') || is(next, "from") || is(next, "into");
        const Token *called = is(next, "as") ? &t[i + 2] : next;
        bool renamed = !ends && !(is_name(called) && hidden_name(own, called->p, called->n));
        if (!top || place[i] != LIST || !begins || renamed || joined || (inserts && selects)) why = SHOW_FIRST;
        // The order of the rows tells something as well.
        for (size_t k = i; k + 1 < n && !why; k++) if (is(&t[k], "by") && t[k + 1].kind == NUMBER) why = SHOW_FIRST;
    }
    free(state); free(rows); free(opened); free(place); free(t);
    return why;
}
