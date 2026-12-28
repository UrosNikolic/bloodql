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
    if (line != 1) return;
    // For a name that nobody made, the engine of JavaScript only knows the statement it stands in.
    char name[128];
    if (sscanf(r->error, "ReferenceError: %127[A-Za-z0-9_$] is not defined", name) == 1) {
        size_t n = strlen(name);
        for (const char *at = p; (at = strstr(at, name)); at++) {
            bool alone = (at == sql || !(isalnum((unsigned char)at[-1]) || strchr("_$.\"'`", at[-1]))) && !(isalnum((unsigned char)at[n]) || at[n] == '_' || at[n] == '$');
            if (alone) { p = at; break; }
        }
    }
    r->position = (uint32_t)(p - sql) + 1;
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

// What an agent writes may read tables and nothing else. JavaScript here could also see the variables of the project, where
// people keep keys, in `process.env`, in `Convex.op` or through a function of Convex itself. So only these calls pass, by a
// list that nothing in the same script can change, and it runs before the script does.
static const char locked[] = "{ const R = Reflect.apply, E = Error, may = { __proto__: null, "
    "\"op random\":1,\"op now\":1,\"op performance_now\":1,\"op performance_time_origin\":1,\"op crypto/randomUUID\":1,\"op crypto/getRandomValues\":1,\"op crypto/subtle/digest\":1,"
    "\"op console/message\":1,\"op console/trace\":1,\"op console/timeStart\":1,\"op console/timeLog\":1,\"op console/timeEnd\":1,\"op error/stack\":1,\"op url/getUrlInfo\":1,"
    "\"op url/getUrlSearchParamPairs\":1,\"op url/stringifyUrlSearchParams\":1,\"op url/updateUrlInfo\":1,\"op textEncoder/encode\":1,\"op textEncoder/encodeInto\":1,\"op textEncoder/decodeSingle\":1,"
    "\"op textEncoder/decode\":1,\"op textEncoder/newDecoder\":1,\"op textEncoder/normalizeLabel\":1,\"op atob\":1,\"op btoa\":1,\"op structuredClone\":1,\"syscall 1.0/queryStream\":1,"
    "\"syscall 1.0/queryCleanup\":1,\"syscall 1.0/db/normalizeId\":1,\"asyncSyscall 1.0/get\":1,\"asyncSyscall 1.0/count\":1,\"asyncSyscall 1.0/queryPage\":1,\"asyncSyscall 1.0/queryStreamNext\":1,"
    "\"asyncSyscall 1.0/storageGetMetadata\":1,\"asyncSyscall 1.0/storageGetUrl\":1,\"asyncSyscall 1.0/getUserIdentity\":1,\"asyncSyscall 1.0/getFunctionMetadata\":1,"
    " }; for (const k of [\"op\", \"asyncOp\", \"syscall\", \"asyncSyscall\", \"jsSyscall\"]) { const f = Convex[k]; Convex[k] = (n, ...a) => { if (typeof n !== \"string\" || may[k + \" \" + n] !== 1)"
    " throw new E(\"Agents only read tables with JavaScript. Variables stay hidden from them, and functions run with call.\"); return R(f, Convex, [n, ...a]); }; } } ";

// Another module could bring its own way in. The word cannot be written in any other way.
static bool imports(const char *sql) {
    for (const char *p = sql; (p = strstr(p, "import")); p += 6) {
        char before = p > sql ? p[-1] : ' ', after = p[6];
        if (!(isalnum((unsigned char)before) || before == '_' || before == '$' || isalnum((unsigned char)after) || after == '_' || after == '$')) return true;
    }
    return false;
}

bool convex_scripted(Convex *c, Request *q, const Statement *st, Result *r, bool *ok) {
    static const char key[] = "convex:/_system/repl/wrappers.js";
    if (!begins(over(st->sql), starts)) return false;
    Buf source = { 0 }, body = { 0 }, reply = { 0 };
    size_t len = 0;
    long skipped = 1;
    char most[24];
    bool agent = c->session->agent;
    if (q->hides) { *ok = service_fail(r, BQL_ERROR, "hidden", "Personal data is hidden here, and JavaScript could show it in another shape. Write it in SQL, or show the data first."); return true; }
    if (agent && imports(st->sql)) { *ok = service_fail(r, BQL_ERROR, "", "Agents cannot import anything here. Write the query itself, such as return await ctx.db.query(\"users\").take(5)."); return true; }
    // A whole module stays as it is, apart from what it has to import.
    if (strstr(st->sql, "export default")) {
        if (!strstr(st->sql, key)) convex_say(&source, "import { query, internalQuery } from \"%s\";%s\n", key, agent ? locked : ""); else skipped = 0;
        buf_say(&source, st->sql);
    } else {
        bool one = single(st->sql, &len);
        convex_say(&source, "import { query } from \"%s\"; %sexport default query({ handler: async (ctx) => { const seen = new Map(), old = Error.prepareStackTrace;"
            " Error.prepareStackTrace = (e, all) => { const f = all.find(f => String(f.getFileName()).endsWith(\"testQuery.js\")); if (f) seen.set(e, f.getLineNumber() + \":\" + f.getColumnNumber()); return old ? old(e, all) : \"\"; };"
            " const run = async () => {%s\n", key, agent ? locked : "", one ? " return (" : "");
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
        } else {
            place(r, st->sql, skipped);
            if (!r->hint && r->error && strstr(r->error, "Default export is not a Convex function")) r->hint = copy_text("Write export default query({ handler: async (ctx) => { … } }), or only what stands inside.");
        }
    }
    // The key was in there.
    if (body.data) memset(body.data, 0, body.len);
    free(source.data);
    free(body.data);
    free(reply.data);
    return true;
}
