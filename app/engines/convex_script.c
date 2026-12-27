// Queries in JavaScript, the way functions of Convex are written. Convex runs them in a box that only reads.
#include "convex.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

// Steps over blanks and comments of JavaScript.
static const char *over(const char *p) {
    for (;;) {
        while (isspace((unsigned char)*p)) p++;
        if (!strncmp(p, "//", 2)) while (*p && *p != '\n') p++;
        else if (!strncmp(p, "/*", 2)) { const char *end = strstr(p + 2, "*/"); p = end ? end + 2 : p + strlen(p); }
        else return p;
    }
}

static bool begins(const char *p, const char *const *words) {
    size_t n = 0;
    while (isalnum((unsigned char)p[n]) || p[n] == '_' || p[n] == '$') n++;
    for (; n && *words; words++) if (strlen(*words) == n && !strncmp(p, *words, n)) return true;
    return false;
}

// No statement of SQL begins with any of these. `app/script.blood` knows the same ones.
static const char *const starts[] = { "ctx", "await", "return", "const", "let", "var", "if", "for", "while", "switch", "try", "throw", "import", "export", "function", "async", "console", NULL };
static const char *const steps[] = { "return", "const", "let", "var", "if", "for", "while", "switch", "try", "throw", "import", "export", "function", NULL };

// What stands for the same text without the semicolon behind it, or the length of all when there is more than one statement.
static bool single(const char *p, size_t *len) {
    int deep = 0;
    if (begins(over(p), steps)) return false;
    for (const char *at = over(p); *at; at = over(at)) {
        if (*at == '"' || *at == '\'' || *at == '`') { char end = *at++; while (*at && *at != end) at += *at == '\\' && at[1] ? 2 : 1; if (*at) at++; continue; }
        if (strchr("([{", *at)) deep++;
        else if (strchr(")]}", *at)) deep--;
        else if (*at == ';' && !deep) { *len = (size_t)(at - p); return !*over(at + 1); }
        at++;
    }
    *len = strlen(p);
    return true;
}

static int bytes_of(unsigned char c) { return c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4; }

// Servers of Convex do not agree on how wide other letters are, so those are written the long way and all of them count the same.
static void plain(Buf *out, const char *p, size_t len) {
    for (const char *end = p + len; p < end; ) {
        unsigned char c = (unsigned char)*p;
        int n = bytes_of(c);
        if (n == 1 || p + n > end) { buf_add(out, p++, 1); continue; }
        uint32_t code = c & (0xFFu >> (n + 1));
        for (int i = 1; i < n; i++) code = code << 6 | ((unsigned char)p[i] & 0x3F);
        if (code > 0xFFFF) { code -= 0x10000; convex_say(out, "\\u%04x\\u%04x", 0xD800 | code >> 10, 0xDC00 | (code & 0x3FF)); } else convex_say(out, "\\u%04x", code);
        p += n;
    }
}

// The place of a mistake comes from inside, since Convex does not say it.
static void place(Result *r, const char *sql, long skipped) {
    char *mark = r->error ? strstr(r->error, " @@") : NULL;
    long line = 0, column = 0;
    if (!mark || sscanf(mark, " @@%ld:%ld@@", &line, &column) != 2) return;
    char *rest = strstr(mark + 3, "@@");
    memmove(mark, rest + 2, strlen(rest + 2) + 1);
    line -= skipped;
    const char *p = sql;
    for (; line > 1 && *p; p++) if (*p == '\n') line--;
    while (line == 1 && column > 1 && *p && *p != '\n') { int n = bytes_of((unsigned char)*p); column -= n == 1 ? 1 : n == 4 ? 12 : 6; while (n-- && *p) p++; }
    if (line == 1) r->position = (uint32_t)(p - sql) + 1;
}

// Convex gives an empty list for a table that is not there, which looks like a table without rows.
static void missing(Convex *c, const char *sql) {
    for (const char *p = sql; (p = strstr(p, "db.query(")); ) {
        p = over(p + 9);
        char end = *p, name[128];
        if (end != '"' && end != '\'' && end != '`') continue;
        const char *from = ++p;
        while (*p && *p != end) p++;
        size_t n = (size_t)(p - from);
        if (!n || n >= sizeof name || memchr(from, '$', n)) continue;
        memcpy(name, from, n);
        name[n] = 0;
        char text[200];
        snprintf(text, sizeof text, "There is no table %s.", name);
        if (!convex_table(c, name)) session_note(c->session, 'w', text);
    }
}

bool convex_scripted(Convex *c, Request *q, const Statement *st, Result *r, bool *ok) {
    static const char key[] = "convex:/_system/repl/wrappers.js";
    if (!begins(over(st->sql), starts)) return false;
    Buf source = { 0 }, body = { 0 }, reply = { 0 };
    size_t len = 0;
    long skipped = 1;
    char most[24];
    // A whole module stays as it is, apart from what it has to import.
    if (strstr(st->sql, "export default")) {
        if (!strstr(st->sql, key)) convex_say(&source, "import { query, internalQuery } from \"%s\";\n", key); else skipped = 0;
        buf_say(&source, st->sql);
    } else {
        bool one = single(st->sql, &len);
        convex_say(&source, "import { query } from \"%s\"; export default query({ handler: async (ctx) => { const seen = new Map(), old = Error.prepareStackTrace;"
            " Error.prepareStackTrace = (e, all) => { const f = all.find(f => String(f.getFileName()).endsWith(\"testQuery.js\")); if (f) seen.set(e, f.getLineNumber() + \":\" + f.getColumnNumber()); return old ? old(e, all) : \"\"; };"
            " const run = async () => {%s\n", key, one ? " return (" : "");
        plain(&source, st->sql, one ? len : strlen(st->sql));
        // A query that nobody asked for its documents gives as many as are shown.
        snprintf(most, sizeof most, "%llu", (unsigned long long)(q->max_rows && q->max_rows < 1000 ? q->max_rows + 1 : 1000));
        convex_say(&source, "\n%s}; try { const out = await run(); return out && typeof out.collect === \"function\" && typeof out.take === \"function\" ? await out.take(%s) : out; }"
            " catch (e) { if (e instanceof Error) try { void e.stack; const at = seen.get(e); if (at) e.message += \" @@\" + at + \"@@\"; } catch {} throw e; } } });", one ? "); " : "", most);
    }
    buf_add(&source, "", 1);
    buf_say(&body, "{\"adminKey\":");
    convex_text(&body, c->session->password);
    buf_say(&body, ",\"args\":{},\"format\":\"convex_encoded_json\",\"bundle\":{\"path\":\"testQuery.js\",\"source\":");
    convex_text(&body, source.data);
    buf_say(&body, "}}");
    buf_add(&body, "", 1);
    Json value = { 0 };
    *ok = convex_send(c, "/api/run_test_function", body.data, true, &reply, r) && convex_value(c, (Json){ reply.data, reply.data + reply.len }, &value, r);
    if (reply.data) convex_logs(c, &reply);
    if (*ok) {
        missing(c, st->sql);
        if (json_kind(value) == 'n' && !strstr(st->sql, "return") && !strstr(st->sql, "export default") && !single(st->sql, &len)) session_note(c->session, 'w', "Write return in front of what you want to see.");
        *ok = convex_rows(c, q, value, (Json){ 0 }, r);
    } else {
        char *wrong = r->error ? strstr(r->error, "SyntaxError: ") : NULL;
        if (wrong && strstr(r->error, "testQuery.js")) {
            char *text = copy_text(wrong + 13);
            size_t n = strlen(text);
            while (n && isspace((unsigned char)text[n - 1])) text[--n] = 0;
            result_fail(r, BQL_ERROR, text);
            free(r->hint);
            r->hint = copy_text("This has to be plain JavaScript, so types of TypeScript have to go.");
            free(text);
        } else place(r, st->sql, skipped);
    }
    // The key was in there.
    if (body.data) memset(body.data, 0, body.len);
    free(source.data);
    free(body.data);
    free(reply.data);
    return true;
}
