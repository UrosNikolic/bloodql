// Takes a file of SQL apart and runs it. It knows quotes, comments, the bodies of functions and triggers, the
// delimiters of MySQL, and the rows that pg_dump writes between statements.
#include "cross.h"
#include "script.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

enum { M_PLAIN, M_LINE = '-', M_BLOCK = '*', M_TAG = '$' };

static bool letter(char c) { return isalnum((unsigned char)c) || c == '_' || (unsigned char)c >= 128; }

bool is_word(const char *p, const char *word) { size_t n = strlen(word); return !strncasecmp(p, word, n) && !letter(p[n]); }

static void afresh(Script *c) {
    c->at = c->begin = c->letters = 0;
    c->mode = M_PLAIN;
    c->deep = c->parens = c->blocks = c->words = 0;
    c->slash = c->solid = c->trigger = c->routine = c->ended = false;
    *c->word = 0;
}

// The word that just ended, which can open or close the body of a routine.
static void word_over(Script *c) {
    if (!c->letters) return;
    c->word[c->letters < sizeof c->word ? c->letters : sizeof c->word - 1] = 0;
    c->letters = 0;
    c->words++;
    const char *w = c->word;
    bool trino = c->engine == 'r', closes = c->ended;
    // A query of Trino can bring a function of its own along, as in `with function f() ... select f()`.
    if (c->words == 1) c->begun = !strcasecmp(w, "create") || (trino && !strcasecmp(w, "with"));
    else if (c->begun && c->words <= 6) {
        if (c->engine == 's' && !strcasecmp(w, "trigger")) c->trigger = true;
        if ((c->engine == 'p' || trino) && (!strcasecmp(w, "function") || !strcasecmp(w, "procedure"))) c->routine = true;
    }
    c->ended = !strcasecmp(w, "end");
    if (!c->routine) return;
    // `end if` closes something that was not counted, and `end case` was closed by its first word.
    if (trino && closes && (!strcasecmp(w, "if") || !strcasecmp(w, "loop") || !strcasecmp(w, "while") || !strcasecmp(w, "repeat"))) { c->blocks++; return; }
    if (trino && closes && !strcasecmp(w, "case")) return;
    if (!strcasecmp(w, "begin") || (c->blocks && !strcasecmp(w, "case"))) c->blocks++;
    else if (c->ended && c->blocks) c->blocks--;
}

// What stands between the rows of a COPY and the next statement.
static size_t take_rows(Script *c, char *data, size_t n, bool last) {
    // The rows end with a line that is only a backslash and a point.
    char *p = data, *end = data + n;
    while (p < end) {
        char *stop = memchr(p, '\n', (size_t)(end - p));
        if (!stop) { if (!last) break; stop = end - 1; }
        size_t len = (size_t)(stop - p) + 1;
        if (p[0] == '\\' && len >= 2 && p[1] == '.' && (len <= 3 || (len == 4 && p[2] == '\r'))) {
            if (!c->data(c, data, (size_t)(p - data), true)) c->src->stopped = true;
            c->copying = false;
            c->line++;
            return (size_t)(stop + 1 - data);
        }
        c->line++;
        p = stop + 1;
    }
    if (last && c->engine == 'p') {
        // Without that line nobody knows how many rows are missing.
        source_fail(c->src, "The file ends in the middle of the rows of a table, so its end is missing.");
        c->src->line = c->line;
        return n;
    }
    if (p > data || last) if (!c->data(c, data, (size_t)(p - data), last)) c->src->stopped = true;
    if (last) c->copying = false;
    return (size_t)(p - data);
}

static bool hand(Script *c, char *data, size_t from, size_t to) {
    while (to > from && isspace((unsigned char)data[to - 1])) to--;
    char kept = data[to];
    data[to] = 0;
    bool more = c->statement(c, data + from, to - from, c->first);
    data[to] = kept;
    if (!more) c->src->stopped = true;
    return more;
}

size_t script_take(Script *c, char *data, size_t n, bool last) {
    size_t used = 0;
    if (!*c->ends) { strcpy(c->ends, ";"); c->line = 1; }
    while (used < n && !c->src->stopped) {
        if (c->copying) {
            size_t k = take_rows(c, data + used, n - used, last);
            used += k;
            if (c->copying) return used;
            afresh(c);
            continue;
        }
        char *from = data + used;
        size_t left = n - used, i = c->at;
        bool found = false;
        // A few letters ahead are looked at, so the last ones wait for what follows them.
        size_t ahead = last ? 0 : 80;
        for (; i + ahead < left; i++) {
            char p = from[i], q = i + 1 < left ? from[i + 1] : 0;
            if (p == '\n') c->line++;
            if (c->mode == M_LINE) { if (p == '\n') c->mode = M_PLAIN; continue; }
            if (c->mode == M_BLOCK) {
                if (p == '*' && q == '/') { i++; if (!--c->deep) c->mode = M_PLAIN; }
                else if (p == '/' && q == '*' && (c->engine == 'p' || c->engine == 't' || c->engine == 'd')) { i++; c->deep++; }
                continue;
            }
            if (c->mode == M_TAG) {
                size_t k = strlen(c->tag);
                if (p == '$' && i + k <= left && !memcmp(from + i, c->tag, k)) { i += k - 1; c->mode = M_PLAIN; }
                continue;
            }
            if (c->mode) {
                if (p == '\\' && c->slash) { if (q == '\n') c->line++; i++; }
                else if (c->mode == ']' && p == ']' && q == ']') i++;
                else if (p == c->mode) c->mode = M_PLAIN;
                continue;
            }
            // T-SQL variables and BEGIN blocks live until GO, even across semicolons.
            if (c->engine == 't' && (p == 'G' || p == 'g') && (q == 'O' || q == 'o')) {
                size_t start = i, end = i + 2;
                while (start && isblank((unsigned char)from[start - 1])) start--;
                while (end < left && isblank((unsigned char)from[end])) end++;
                // `GO 5` runs what stands before it five times.
                uint64_t times = 1;
                size_t digits = end;
                if (end > i + 2 && end < left && isdigit((unsigned char)from[end])) {
                    for (times = 0; end < left && isdigit((unsigned char)from[end]); end++) if (end - digits < 10) times = times * 10 + (uint64_t)(from[end] - '0');
                    digits = end;
                    while (end < left && isblank((unsigned char)from[end])) end++;
                } else digits = i + 2;
                if (end >= left - 1 && !last) break;
                if ((!start || from[start - 1] == '\n' || from[start - 1] == '\r') &&
                    (end == left || from[end] == '\r' || from[end] == '\n' ||
                     (end + 1 < left && from[end] == '-' && from[end + 1] == '-'))) {
                    if (c->solid) for (uint64_t k = 0; k < times; k++) if (!hand(c, from, c->begin, start)) return used;
                    used += digits;
                    afresh(c);
                    found = true;
                    break;
                }
            }
            bool fresh = !c->solid;
            if (fresh) {
                if (isspace((unsigned char)p)) continue;
                // These lines are for the program that usually reads the file.
                bool meta = (c->engine == 'p' && p == '\\') || (c->engine == 'm' && !strncasecmp(from + i, "delimiter", 9 < left - i ? 9 : left - i) && left - i > 9 && isblank((unsigned char)from[i + 9]));
                if (meta) {
                    char *stop = memchr(from + i, '\n', left - i);
                    if (!stop) { if (!last) break; stop = from + left; }
                    size_t len = (size_t)(stop - from) - i;
                    c->first = c->line;
                    if (c->engine == 'm') {
                        char *w = from + i + 9;
                        while (w < stop && isspace((unsigned char)*w)) w++;
                        size_t k = 0;
                        for (; w < stop && !isspace((unsigned char)*w) && k < sizeof c->ends - 1; w++) c->ends[k++] = *w;
                        c->ends[k] = 0;
                        if (!k) strcpy(c->ends, ";");
                    } else if (!hand(c, from, i, i + len)) return used;
                    used += i + len;
                    afresh(c);
                    found = true;
                    break;
                }
            }
            if (letter(p)) {
                if (fresh) { c->solid = true; c->begin = i; c->first = c->line; }
                if (c->letters < sizeof c->word - 1) c->word[c->letters] = p;
                c->letters++;
                continue;
            }
            char before = c->letters == 1 ? c->word[0] : 0;
            word_over(c);
            if ((p == '-' && q == '-' && (c->engine != 'm' || i + 2 >= left || (unsigned char)from[i + 2] <= ' ')) || (p == '#' && (c->engine == 'm' || (c->engine == 'c' && (q == ' ' || q == '!'))))) { c->mode = M_LINE; i += p == '-'; continue; }
            if (p == '/' && q == '*') {
                // What MySQL and MariaDB keep in such a comment is run.
                size_t sign = i + 2 < left && from[i + 2] == 'M' ? i + 3 : i + 2;
                if (c->engine == 'm' && sign < left && from[sign] == '!' && fresh) { c->solid = true; c->begin = i; c->first = c->line; }
                c->mode = M_BLOCK;
                c->deep = 1;
                i++;
                continue;
            }
            size_t k = strlen(c->ends);
            bool open = c->parens > 0 || c->blocks > 0 || (c->trigger && !c->ended);
            if (c->engine != 't' && p == *c->ends && i + k <= left && !memcmp(from + i, c->ends, k) && !open) {
                if (c->solid && !hand(c, from, c->begin, i)) return used;
                used += i + k;
                bool rows = c->copying;
                afresh(c);
                if (rows) {
                    // The rows begin on the next line.
                    while (used < n && data[used] != '\n') used++;
                    if (used < n) { used++; c->line++; }
                }
                found = true;
                break;
            }
            if (isspace((unsigned char)p)) continue;
            if (fresh) { c->solid = true; c->begin = i; c->first = c->line; }
            if (p != ';') c->ended = false;
            if (c->engine == 'p') { if (p == '(') c->parens++; else if (p == ')' && c->parens) c->parens--; }
            if (p == '\'' || p == '"' || (p == '`' && c->engine != 'p' && c->engine != 'r' && c->engine != 'd')) {
                c->mode = p;
                c->slash = c->engine == 'm' || c->engine == 'c' ? p != '`' || c->engine == 'c' : (c->engine == 'p' || c->engine == 'd') && p == '\'' && (before | 32) == 'e';
            } else if (p == '[' && c->engine == 't') {
                c->mode = ']';
                c->slash = false;
            } else if (p == '$' && (c->engine == 'p' || c->engine == 'c' || c->engine == 'r' || c->engine == 'd')) {
                size_t e = i + 1;
                while (e < left && e - i < sizeof c->tag - 2 && letter(from[e])) e++;
                if (e < left && from[e] == '$' && !isdigit((unsigned char)q)) {
                    memcpy(c->tag, from + i, e - i + 1);
                    c->tag[e - i + 1] = 0;
                    c->mode = M_TAG;
                    i = e;
                }
            }
        }
        if (found) continue;
        c->at = i;
        if (!last) return used;
        word_over(c);
        // The last statement may do without its end.
        if (c->mode == M_BLOCK || (c->mode && c->mode != M_LINE)) source_fail(c->src, "A quote or a comment that begins in this statement is never closed.");
        if (c->src->problem) { c->src->line = c->first; return used; }
        if (c->solid) hand(c, from, c->begin, left);
        used = n;
    }
    return used;
}

// ---- running it

enum { TOGETHER = 500 };

typedef struct {
    Session *s;
    Request *q;
    Result *r;
    char engine;
    // Everything goes in together, or each statement for itself with what fails left out.
    bool skip, open;
    uint64_t done, bads, failed, tables;
    Buf list;
    bool dead;
    // Statements that wait to travel together, and the lines they are on.
    bool far;
    Buf group;
    uint64_t lines[TOGETHER];
    uint32_t waits;
} Run;

static bool raw_run(Run *u, const char *sql) {
    Statement st = { .sql = sql, .expected = -1 };
    // A script may ask for rows, which nobody looks at here.
    Request q = { .max_rows = 1 };
    return u->s->engine->loader->statement(u->s, &q, &st, u->r);
}

static bool failed(Run *u, const char *sql, size_t n, uint64_t line) {
    Result *r = u->r;
    if (r->status == BQL_LOST || r->status == BQL_CANCELLED || u->s->cancelled) return false;
    u->failed++;
    // Between two GO there can be many statements, and the server says in which line the mistake is.
    if (u->engine == 't' && r->position > 1) {
        const char *from = sql, *end = sql + n;
        uint64_t down = 0;
        for (uint32_t left = r->position - 1; sql < end && left; sql++) if (((uint8_t)sql[1] & 0xC0) != 0x80) { left--; if (*sql == '\n') down++; }
        if (sql < end) { line += down; n = (size_t)(end - sql); } else sql = from;
    }
    r->position = 0;
    if (u->bads < 10000) {
        u->bads++;
        // Kept as texts that end with a zero byte, until everything is over.
        char at[24];
        buf_add(&u->list, at, (size_t)snprintf(at, sizeof at, "%llu", (unsigned long long)line) + 1);
        size_t k = n > 300 ? 300 : n;
        while (k && k < n && ((uint8_t)sql[k] & 0xC0) == 0x80) k--;
        buf_add(&u->list, sql, k);
        buf_add(&u->list, "", 1);
        const char *why = r->error ? r->error : "This statement failed.";
        buf_add(&u->list, why, strlen(why) + 1);
    }
    if (!u->skip) return false;
    free(r->error);
    r->error = NULL;
    r->status = BQL_OK;
    return true;
}

static bool about_people(const char *sql, size_t n) {
    if (is_word(sql, "grant") || is_word(sql, "revoke") || is_word(sql, "alter default privileges")) return true;
    if (!is_word(sql, "alter")) return false;
    // It stands at the very end, where no name in quotes can be mistaken for it.
    const char *own = NULL;
    for (const char *p = sql; (p = strcasestr(p, " owner to ")); p++) own = p;
    return own && !memchr(own, ';', n - (size_t)(own - sql));
}

// A newer pg_dump turns off what this server does not have. Then it is off already.
static bool turns_off_unknown(Run *u, const char *sql) {
    char name[64];
    const char *p = sql + 3;
    while (isspace((unsigned char)*p)) p++;
    size_t n = 0;
    while (n < sizeof name - 1 && letter(p[n])) { name[n] = p[n]; n++; }
    name[n] = 0;
    for (p += n; *p == ' ' || *p == '='; p++) {}
    if (!n || (strcmp(p, "0") && strcasecmp(p, "off") && strcasecmp(p, "false"))) return false;
    char ask[160];
    snprintf(ask, sizeof ask, "select 1 where not exists (select 1 from pg_catalog.pg_settings where name = lower('%s'))", name);
    Statement st = { .sql = ask, .expected = -1 };
    Request q = { .max_rows = 1 };
    Result *r = result_new();
    u->s->engine->loader->statement(u->s, &q, &st, r);
    bool unknown = r->status == BQL_OK && r->rows == 1;
    result_drop(r);
    return unknown;
}

static void went_well(Run *u, const char *sql) {
    u->done++;
    if (u->engine != 'p' && is_word(sql, "create")) { const char *p = sql + 6; while (isspace((unsigned char)*p)) p++; u->tables += is_word(p, "table"); }
}

// Sends what waits. After one that failed and may be left out, the others go on.
// Where no transaction can stay open, a group is kept or taken back as a whole.
static bool whole_groups(const Run *u) { return u->engine == 's' && u->s->engine->lasting && !u->skip; }

static bool send_group(Run *u) {
    const char *p = u->group.data;
    uint32_t at = 0;
    bool ok = true, one = whole_groups(u);
    while (ok && at < u->waits) {
        uint32_t done = 0;
        bool all = u->s->engine->loader->together(u->s, p, u->waits - at, &done, u->r);
        for (uint32_t i = 0; i < done; i++) { went_well(u, p); p += strlen(p) + 1; }
        at += done;
        if (all) break;
        if (at == u->waits) { ok = false; break; }
        // It all went as one, and nobody said which of them it was.
        if (one && done == 0 && u->waits - at > 1) { ok = false; break; }
        size_t n = strlen(p);
        ok = failed(u, p, n, u->lines[at++]);
        p += n + 1;
    }
    u->waits = 0;
    u->group.len = 0;
    return ok;
}

static bool one_statement(Script *c, char *sql, size_t n, uint64_t line) {
    Run *u = c->arg;
    Session *s = u->s;
    if (s->cancelled) return false;
    s->seen_rows = u->q->backup ? u->tables : u->done;
    if (*sql == '\\') {
        static const char *const fine[] = { "\\restrict", "\\unrestrict", "\\encoding", "\\echo", "\\pset", "\\timing", "\\set", "\\unset", "\\qecho" };
        for (size_t i = 0; i < sizeof fine / sizeof *fine; i++) if (!strncmp(sql, fine[i], strlen(fine[i]))) return true;
        if (u->waits && !send_group(u)) return false;
        result_fail(u->r, BQL_ERROR, "This line is a command for psql, and not SQL.");
        return failed(u, sql, n, line);
    }
    if (u->q->bare && about_people(sql, n)) return true;
    if (u->engine == 'p' && is_word(sql, "set") && turns_off_unknown(u, sql)) return true;
    bool turns = is_word(sql, "begin") || is_word(sql, "commit") || is_word(sql, "start transaction") || (is_word(sql, "end") && n < 20);
    // A statement that fails in a transaction of DuckDB takes all others along, so none is kept open where some may fail.
    if ((u->engine == 's' && s->engine->lasting) || (u->engine == 'd' && u->skip)) { if (turns) return true; }
    else if (!u->skip && (u->engine == 'p' || u->engine == 's' || u->engine == 't' || u->engine == 'd')) {
        // It all stays one transaction, also where the file has its own. SQLite only listens to a PRAGMA outside of one.
        if (u->engine == 't') {
            if (!sqlserver_managed_sql(sql)) {
                result_fail(u->r, BQL_ERROR, "Remove procedures and transaction commands before importing a SQL Server file in one transaction.");
                return failed(u, sql, n, line);
            }
        } else if (turns) return true;
        if (!u->open && !(u->engine == 's' && is_word(sql, "pragma"))) {
            // A PRAGMA that waits has to be there before this begins.
            if (u->waits && !send_group(u)) return false;
            if (!raw_run(u, u->engine == 's' ? "BEGIN IMMEDIATE" : u->engine == 't' ? "BEGIN TRANSACTION" : "BEGIN")) return false;
            u->open = true;
        }
    }
    bool rows = false;
    if (u->engine == 'p' && is_word(sql, "copy")) {
        const char *p = strcasestr(sql, "from stdin");
        rows = p && !letter(p[10]);
    }
    if (rows) {
        if (!s->engine->loader->copied(s, sql, 0, false, true, u->r)) {
            // The rows of a table that is not there are read over.
            if (!failed(u, sql, n, line)) return false;
            u->dead = true;
        }
        c->copying = true;
        c->first = line;
        return true;
    }
    if (u->far) {
        buf_add(&u->group, sql, strlen(sql) + 1);
        u->lines[u->waits++] = line;
        return u->waits < TOGETHER && u->group.len < 1 << 20 ? true : send_group(u);
    }
    if (!raw_run(u, sql)) return failed(u, sql, n, line);
    went_well(u, sql);
    return true;
}

static bool some_rows(Script *c, const char *data, size_t n, bool done) {
    Run *u = c->arg;
    if (u->s->cancelled) return false;
    if (u->dead) { if (done) u->dead = false; return true; }
    if (u->s->engine->loader->copied(u->s, data, n, done, false, u->r)) { if (done) { u->done++; u->tables++; } return true; }
    u->dead = !done;
    return failed(u, "COPY", 4, c->first);
}

void script_run(Session *s, Request *q, Result *r) {
    if (q->list[0].params < 7 || !s->engine->loader) { result_fail(r, BQL_ERROR, "This cannot be imported here."); return; }
    if (s->open) { result_fail(r, BQL_ERROR, "A transaction is open here. Commit it or roll it back first."); return; }
    Run u = { .s = s, .q = q, .r = r, .engine = s->engine->speaks };
    u.skip = q->list[0].values[6] && *q->list[0].values[6] == '1';
    // Reading may have left it on.
    if (s->engine == &sqlite_engine && !raw_run(&u, "PRAGMA query_only = OFF")) return;
    u.far = s->engine->loader->far && s->engine->loader->far(s) && !(s->engine->lasting && u.skip);
    Source *src = source_from(&q->list[0]);
    Script c = { .engine = u.engine, .statement = one_statement, .data = some_rows, .arg = &u, .src = src };
    src->form = FORM_SQL;
    src->script = &c;
    src->seen = &s->seen_bytes;
    s->seen_rows = s->seen_bytes = 0;
    if (s->engine->loader->open && !s->engine->loader->open(s, r)) { source_free(src); return; }
    bool read = source_read(src);
    if (u.waits && r->status == BQL_OK && !s->cancelled) read = send_group(&u) && read;
    bool ok = read && r->status == BQL_OK && !s->cancelled;
    if (u.open) {
        char *why = r->error ? copy_text(r->error) : NULL;
        uint32_t status = r->status;
        // A script can end the transaction on its own, and then there is nothing left to take back.
        if (!raw_run(&u, ok ? "COMMIT" : "ROLLBACK") && ok) ok = false;
        else if (why) { result_fail(r, status, why); }
        free(why);
    }
    if (src->problem) {
        char why[600];
        // The lines of a backup that is read through a pipe are no lines of a file somebody could open.
        if (is_cross(src->path)) snprintf(why, sizeof why, "%s", src->problem);
        else snprintf(why, sizeof why, "Line %llu. %s", (unsigned long long)(src->line ? src->line : 1), src->problem);
        result_fail(r, BQL_ERROR, why);
        ok = false;
    }
    if (s->cancelled && !ok) result_fail(r, BQL_CANCELLED, "Stopped.");
    bool kept = s->engine->lasting || u.skip || u.engine == 'm' || u.engine == 'r';
    r->affected = ok || kept ? u.done : 0;
    r->written = u.failed;
    // What the script set for the session, such as a search path, must not stay.
    char *error = r->error, *code = r->code;
    uint32_t status = r->status;
    r->error = r->code = NULL;
    if (s->conn) s->engine->close(s);
    r->error = error;
    r->code = code;
    r->status = status;
    s->open = false;
    result_columns(r, 0);
    if (u.bads) {
        static const char *const names[] = { "Line", "Statement", "Problem" }, *const types[] = { "bigint", "text", "text" };
        result_columns(r, 3);
        for (int i = 0; i < 3; i++) { r->names[i] = copy_text(names[i]); r->types[i] = copy_text(types[i]); }
        for (const char *p = u.list.data, *end = p + u.list.len; p < end; p += strlen(p) + 1) result_value(r, p, strlen(p), false);
    }
    free(u.list.data);
    free(u.group.data);
    free(r->command);
    r->command = copy_text("SCRIPT");
    source_free(src);
}
