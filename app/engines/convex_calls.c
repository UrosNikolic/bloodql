// The functions and crons of a Convex project, and `call shop:list({ city: "Oslo" })`, whose answer comes as rows.
#include "convex.h"

#include <openssl/evp.h>
#include <strings.h>

enum { QUERY, MUTATION, ACTION, HTTP };

struct Function {
    // As people call it, such as `shop:list`, and with the file as Convex has it.
    char *name, *id;
    // The path and the id of the component that has it, or null for the app itself.
    const char *path, *component;
    int kind;
    bool internal;
    Json args, returns;
};

void convex_functions_free(Convex *c) {
    for (uint32_t i = 0; i < c->function_count; i++) { free(c->functions[i].name); free(c->functions[i].id); }
    free(c->functions);
    c->functions = NULL;
    c->function_count = 0;
    c->listed = false;
}

// ---- which functions there are

// `shop.js:list` is `shop:list` for people, and the default function of a file has the name of the file.
char *convex_short_name(const char *id, const char *path) {
    const char *colon = strrchr(id, ':');
    size_t n = colon ? (size_t)(colon - id) : strlen(id);
    if (n > 3 && !strncmp(id + n - 3, ".js", 3)) n -= 3;
    Buf out = { 0 };
    if (path) convex_say(&out, "%s/", path);
    buf_add(&out, id, n);
    if (colon && strcmp(colon, ":default")) buf_say(&out, colon);
    buf_add(&out, "", 1);
    return out.data;
}

static void add_function(Convex *c, Function f) {
    if (!(c->function_count & (c->function_count - 1))) {
        c->functions = realloc(c->functions, (c->function_count ? (size_t)c->function_count * 2 : 1) * sizeof f);
        if (!c->functions) abort();
    }
    c->functions[c->function_count++] = f;
}

// A type of the schema, which comes as text from the newer function and as it is from the older one.
static Json type_in(Convex *c, Json v) {
    if (json_kind(v) != '"') return v;
    char *text = json_string(v);
    if (!text) return (Json){ 0 };
    convex_keep(c, text);
    Json in = { text, text + strlen(text) };
    return json_kind(in) == '{' ? in : (Json){ 0 };
}

static void take_functions(Convex *c, const Place *p, Json list) {
    static const char *const names[] = { "identifier", "functionType", "visibility", "args", "returns", "method", "path" };
    Json f[7];
    if (!json_into(&list, '[')) return;
    while (json_more(&list, ']')) {
        Json one = json_next(&list);
        if (!json_fields(&one, names, f, 7)) return;
        Function it = { .path = p ? p->path : NULL, .component = p ? p->id : NULL };
        if (json_is(f[1], "HttpAction")) {
            char *method = json_string(f[5]), *path = json_string(f[6]);
            Buf name = { 0 };
            convex_say(&name, "%s %s", method ? method : "", path ? path : "");
            buf_add(&name, "", 1);
            it.name = name.data;
            it.kind = HTTP;
            free(method);
            free(path);
        } else {
            it.id = json_string(f[0]);
            if (!it.id) continue;
            it.name = convex_short_name(it.id, it.path);
            it.kind = json_is(f[1], "Mutation") ? MUTATION : json_is(f[1], "Action") ? ACTION : QUERY;
            it.internal = json_is(json_get(f[2], "kind"), "internal");
            it.args = type_in(c, f[3]);
            it.returns = type_in(c, f[4]);
        }
        add_function(c, it);
    }
}

// The functions of the app or of one component, a page at a time. An older server only knows them all at once.
static bool list_of(Convex *c, const Place *p, Result *r) {
    char *cursor = NULL;
    bool ok = true;
    for (bool over = false; ok && !over;) {
        Buf reply = { 0 }, args = { 0 };
        Json value;
        buf_say(&args, "{\"componentId\":");
        convex_text(&args, p ? p->id : NULL);
        buf_say(&args, ",\"paginationOpts\":{\"numItems\":200,\"cursor\":");
        convex_text(&args, cursor);
        buf_say(&args, "}}");
        buf_add(&args, "", 1);
        Result *why = result_new();
        if (convex_call(c, "query", "_system/cli/modules:paginatedApiSpec", NULL, args.data, true, &reply, &value, why)) {
            Json page = json_get(value, "page");
            take_functions(c, p, page);
            free(cursor);
            cursor = json_string(json_get(value, "continueCursor"));
            over = !cursor || json_kind(json_get(value, "isDone")) != 'f';
            free(reply.data);
        } else {
            args.len = 0;
            buf_say(&args, "{\"componentId\":");
            convex_text(&args, p ? p->id : NULL);
            buf_say(&args, "}");
            buf_add(&args, "", 1);
            ok = convex_call(c, "query", "_system/cli/modules:apiSpec", NULL, args.data, true, &reply, &value, r);
            if (ok) { take_functions(c, p, value); convex_keep(c, reply.data); } else free(reply.data);
            over = true;
        }
        result_drop(why);
        free(args.data);
    }
    free(cursor);
    return ok;
}

static bool functions(Convex *c, Result *r) {
    if (c->listed) return true;
    convex_functions_free(c);
    bool ok = list_of(c, NULL, r);
    for (uint32_t i = 0; ok && i < c->place_count; i++) ok = list_of(c, &c->places[i], r);
    c->listed = ok;
    return ok;
}

static const char *const kinds[] = { "query", "mutation", "action", "http action" };

static void say_type(Buf *out, Json type) {
    if (type.p) convex_type_text(out, type, 0);
    buf_add(out, "", 1);
}

static bool tell_functions(Convex *c, Result *r) {
    if (c->told_functions) return true;
    if (!functions(c, r)) return false;
    Buf all = { 0 };
    buf_say(&all, "BEGIN;CREATE TEMP TABLE _convex_functions (name, component, type, visibility, takes, args, returns);\nCREATE TEMP TABLE _convex_arguments (function, name, type, optional);\n");
    for (uint32_t i = 0; i < c->function_count; i++) {
        const Function *f = &c->functions[i];
        static const char *const names[] = { "type", "value" }, *const about[] = { "fieldType", "optional" };
        Buf args = { 0 }, returns = { 0 }, takes = { 0 };
        Json g[2], h[2], at = f->args;
        say_type(&args, f->args);
        say_type(&returns, f->returns);
        if (json_fields(&at, names, g, 2) && json_is(g[0], "object") && json_into(&g[1], '{')) {
            while (json_more(&g[1], '}')) {
                Json key = json_next(&g[1]), value = json_next(&g[1]);
                char *name = json_string(key);
                if (!name || !json_fields(&value, about, h, 2)) { free(name); break; }
                bool optional = json_kind(h[1]) == 't';
                Buf type = { 0 };
                say_type(&type, h[0]);
                convex_sql(&all, "INSERT INTO _convex_arguments VALUES (%Q, %Q, %Q, %d);\n", f->name, name, type.data, optional);
                convex_say(&takes, "%s%s%s", takes.len ? ", " : "", name, optional ? "?" : "");
                free(type.data);
                free(name);
            }
        }
        buf_add(&takes, "", 1);
        convex_sql(&all, "INSERT INTO _convex_functions VALUES (%Q, %Q, %Q, %Q, %Q, %Q, %Q);\n", f->name, f->path ? f->path : "", kinds[f->kind], f->internal ? "internal" : "public",
                   f->kind == HTTP ? "" : takes.data, f->args.p ? args.data : NULL, f->returns.p ? returns.data : NULL);
        free(args.data);
        free(returns.data);
        free(takes.data);
    }
    buf_say(&all, "COMMIT;");
    buf_add(&all, "", 1);
    bool ok = sqlite3_exec(c->shape.here, all.data, NULL, NULL, NULL) == SQLITE_OK;
    free(all.data);
    c->told_functions = ok;
    return ok || service_fail(r, BQL_ERROR, "", sqlite3_errmsg(c->shape.here));
}

// ---- crons

static long number_in(Json v, const char *name, long otherwise) {
    Json in = json_get(v, name);
    if (!in.p) return otherwise;
    Buf plain = { 0 };
    static const char whole[] = "{\"type\":\"bigint\"}";
    convex_plain(&plain, in, (Json){ whole, whole + sizeof whole - 1 });
    buf_add(&plain, "", 1);
    long n = (long)strtod(plain.data, NULL);
    free(plain.data);
    return n;
}

// When a cron runs, as somebody would say it. Convex has all of its hours in UTC.
static void schedule_text(Buf *out, Json how) {
    static const char *const days[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
    Json type = json_get(how, "type");
    long minute = number_in(how, "minuteUTC", 0), hour = number_in(how, "hourUTC", 0);
    if (json_is(type, "interval")) {
        long n = number_in(how, "seconds", 0);
        const char *unit = "second";
        if (n && n % 3600 == 0) { n /= 3600; unit = "hour"; } else if (n && n % 60 == 0) { n /= 60; unit = "minute"; }
        if (n == 1) convex_say(out, "every %s", unit); else convex_say(out, "every %ld %ss", n, unit);
    } else if (json_is(type, "hourly")) convex_say(out, "every hour at minute %ld", minute);
    else if (json_is(type, "daily")) convex_say(out, "every day at %02ld:%02ld UTC", hour, minute);
    else if (json_is(type, "weekly")) { long day = number_in(how, "dayOfWeek", 0); convex_say(out, "every %s at %02ld:%02ld UTC", day >= 0 && day < 7 ? days[day] : "week", hour, minute); }
    else if (json_is(type, "monthly")) convex_say(out, "on day %ld of every month at %02ld:%02ld UTC", number_in(how, "day", 1), hour, minute);
    else { char *text = json_string(json_get(how, "cronExpr")); buf_say(out, text ? text : ""); free(text); }
}

// A time that Convex keeps in nanoseconds, in the milliseconds that it has everywhere else.
static void time_text(Buf *out, Json ns) {
    if (!ns.p || json_kind(ns) == 'n') { buf_say(out, "NULL"); return; }
    static const char whole[] = "{\"type\":\"bigint\"}";
    Buf plain = { 0 };
    convex_plain(&plain, ns, (Json){ whole, whole + sizeof whole - 1 });
    buf_add(&plain, "", 1);
    convex_say(out, "%lld", strtoll(plain.data, NULL, 10) / 1000000);
    free(plain.data);
}

// How a run of a cron ended, in one word, and what went wrong.
static const char *ending(Json status, Buf *error) {
    Json type = json_get(status, "type"), e = json_get(status, "error");
    if (json_kind(e) == '"') { char *text = json_string(e); buf_say(error, text ? text : ""); free(text); }
    else if (json_is(type, "err") && e.p) buf_add(error, e.p, (size_t)(e.end - e.p));
    buf_add(error, "", 1);
    return json_is(type, "success") ? "success" : json_is(type, "canceled") ? "canceled" : "failed";
}

// Convex keeps the last few runs of each cron.
static void one_cron_run(Buf *out, const char *path, Json run) {
    static const char *const names[] = { "name", "udfPath", "ts", "status", "executionTime", "logLines" };
    Json f[6];
    if (!json_fields(&run, names, f, 6)) return;
    char *name = json_string(f[0]), *id = json_string(f[1]), *function = id ? convex_short_name(id, path) : NULL;
    Json said = json_get(f[5], "logLines");
    Buf at = { 0 }, error = { 0 }, took = { 0 };
    time_text(&at, f[2]);
    buf_add(&at, "", 1);
    const char *how = ending(f[3], &error);
    if (f[4].p && json_kind(f[4]) != 'n') { buf_add(&took, f[4].p, (size_t)(f[4].end - f[4].p)); buf_say(&took, " * 1000"); } else buf_say(&took, "NULL");
    buf_add(&took, "", 1);
    char *lines = json_kind(said) == '[' && said.end - said.p > 2 ? copy_bytes((const uint8_t *)said.p, (size_t)(said.end - said.p)) : NULL;
    convex_sql(out, "INSERT INTO _convex_cron_runs VALUES (%Q, %Q, %Q, %s, %Q, %Q, %s, %Q);\n", name, path ? path : "", function, at.data, how, *error.data ? error.data : NULL, took.data, lines);
    free(at.data); free(error.data); free(took.data); free(lines); free(name); free(id); free(function);
}

static void one_cron(Buf *out, const char *path, Json job) {
    static const char *const names[] = { "name", "cronSpec", "lastRun", "nextRun" };
    Json f[4];
    if (!json_fields(&job, names, f, 4)) return;
    char *name = json_string(f[0]), *what = json_string(json_get(f[1], "udfPath")), *made = what ? convex_short_name(what, path) : NULL;
    Json said = json_get(json_get(f[2], "logLines"), "logLines");
    Buf when = { 0 }, args = { 0 }, next = { 0 }, last = { 0 }, error = { 0 };
    schedule_text(&when, json_get(f[1], "cronSchedule"));
    // The arguments are bytes that hold a list with a single object.
    convex_unpack(&args, json_get(f[1], "udfArgs"));
    if (args.len > 2 && *args.data == '[') { memmove(args.data, args.data + 1, args.len - 2); args.len -= 2; }
    const char *how = ending(json_get(f[2], "status"), &error);
    time_text(&next, json_get(f[3], "nextTs"));
    time_text(&last, json_get(f[2], "ts"));
    Buf *const all[] = { &when, &args, &next, &last };
    for (size_t i = 0; i < sizeof all / sizeof *all; i++) buf_add(all[i], "", 1);
    bool logs = json_kind(said) == '[' && said.end - said.p > 2;
    char *lines = logs ? copy_bytes((const uint8_t *)said.p, (size_t)(said.end - said.p)) : NULL;
    convex_sql(out, "INSERT INTO _convex_crons VALUES (%Q, %Q, %Q, %Q, %Q, %s, %s, %Q, %Q, %Q, %Q);\n", name, path ? path : "", when.data, made, args.data, next.data, last.data,
               !f[2].p || json_kind(f[2]) == 'n' ? NULL : how, *error.data ? error.data : NULL,
               json_is(json_get(json_get(f[3], "state"), "type"), "inProgress") ? "running" : "waiting", lines);
    for (size_t i = 0; i < sizeof all / sizeof *all; i++) free(all[i]->data);
    free(error.data); free(lines); free(name); free(what); free(made);
}

// The runs that Convex remembers come along when somebody asks for them.
static bool tell_crons(Convex *c, bool runs, Result *r) {
    Buf all = { 0 };
    bool ok = true;
    buf_say(&all, "DROP TABLE IF EXISTS _convex_crons;BEGIN;CREATE TEMP TABLE _convex_crons (name, component, schedule, function, args, next_run, last_run, last_result, last_error, state, logs);\n");
    if (runs) buf_say(&all, "DROP TABLE IF EXISTS _convex_cron_runs;CREATE TEMP TABLE _convex_cron_runs (cron, component, function, at, result, error, took, logs);\n");
    for (uint32_t i = 0; ok && i <= c->place_count; i++) {
        const Place *p = i ? &c->places[i - 1] : NULL;
        Buf reply = { 0 }, args = { 0 };
        Json value[2] = { 0 };
        Asks asks = { 0 };
        buf_say(&args, "{\"componentId\":");
        convex_text(&args, p ? p->id : NULL);
        buf_say(&args, "}");
        buf_add(&args, "", 1);
        convex_add(&asks, "_system/frontend/listCronJobs", NULL, args.data);
        if (runs) convex_add(&asks, "_system/frontend/listCronJobRuns", NULL, args.data);
        ok = convex_ask(c, &asks, "query", true, &reply, value, r);
        if (ok && json_into(&value[0], '[')) while (json_more(&value[0], ']')) one_cron(&all, p ? p->path : NULL, json_next(&value[0]));
        if (ok && runs && json_into(&value[1], '[')) while (json_more(&value[1], ']')) one_cron_run(&all, p ? p->path : NULL, json_next(&value[1]));
        free(args.data);
        free(reply.data);
    }
    buf_say(&all, "COMMIT;");
    buf_add(&all, "", 1);
    ok = ok && (sqlite3_exec(c->shape.here, all.data, NULL, NULL, NULL) == SQLITE_OK || service_fail(r, BQL_ERROR, "", sqlite3_errmsg(c->shape.here)));
    free(all.data);
    return ok;
}

static bool there(Json v) { return v.p && json_kind(v) != 'n'; }

// What still waits to run, or runs, in the app and in its components. The table `_scheduled_functions` only has what the
// app itself scheduled.
static bool tell_waiting(Convex *c, Result *r) {
    enum { PAGE = 200, MOST = 1000 };
    Buf all = { 0 };
    bool ok = true;
    buf_say(&all, "DROP TABLE IF EXISTS _convex_waiting;BEGIN;CREATE TEMP TABLE _convex_waiting (id, component, function, args, at, state);\n");
    for (uint32_t i = 0; ok && i <= c->place_count; i++) {
        const Place *p = i ? &c->places[i - 1] : NULL;
        char *cursor = NULL;
        uint32_t seen = 0;
        for (bool over = false; ok && !over;) {
            static const char *const names[] = { "_id", "argsId", "nextTs", "state", "udfArgs", "udfPath" };
            Buf reply = { 0 }, said = { 0 }, args = { 0 };
            Json value = { 0 }, f[PAGE][6], given[PAGE] = { 0 };
            uint32_t n = 0, asked = 0;
            Asks asks = { 0 };
            buf_say(&args, "{\"componentId\":");
            convex_text(&args, p ? p->id : NULL);
            convex_say(&args, ",\"paginationOpts\":{\"numItems\":%d,\"cursor\":", PAGE);
            convex_text(&args, cursor);
            buf_say(&args, "}}");
            buf_add(&args, "", 1);
            ok = convex_call(c, "query", "_system/frontend/paginatedScheduledJobs", NULL, args.data, true, &reply, &value, r);
            free(args.data);
            free(cursor);
            cursor = ok ? json_string(json_get(value, "continueCursor")) : NULL;
            over = !cursor || json_kind(json_get(value, "isDone")) != 'f';
            Json page = json_get(value, "page");
            if (ok && json_into(&page, '[')) while (n < PAGE && json_more(&page, ']')) { Json one = json_next(&page); if (json_fields(&one, names, f[n], 6)) n++; }
            // The arguments are kept apart, except for old jobs.
            for (uint32_t k = 0; ok && k < n; k++) if (there(f[k][1])) {
                Buf one = { 0 };
                buf_say(&one, "{\"componentId\":");
                convex_text(&one, p ? p->id : NULL);
                convex_say(&one, ",\"argsId\":%.*s}", (int)(f[k][1].end - f[k][1].p), f[k][1].p);
                buf_add(&one, "", 1);
                convex_add(&asks, "_system/frontend/scheduler:getArgs", NULL, one.data);
                asked++;
                free(one.data);
            }
            if (ok && asked) ok = convex_ask(c, &asks, "query", true, &said, given, r);
            for (uint32_t k = 0, g = 0; ok && k < n; k++) {
                Json type = json_get(f[k][3], "type"), packed = there(f[k][1]) ? json_get(given[g++], "args") : f[k][4];
                char *id = json_string(f[k][0]), *path = json_string(f[k][5]), *function = path ? convex_short_name(path, p ? p->path : NULL) : NULL;
                Buf at = { 0 }, plain = { 0 };
                time_text(&at, f[k][2]);
                buf_add(&at, "", 1);
                if (there(packed)) convex_unpack(&plain, packed);
                if (plain.len > 2 && *plain.data == '[') { memmove(plain.data, plain.data + 1, plain.len - 2); plain.len -= 2; }
                buf_add(&plain, "", 1);
                convex_sql(&all, "INSERT INTO _convex_waiting VALUES (%Q, %Q, %Q, %Q, %s, %Q);\n", id, p ? p->path : "", function, plain.data, at.data, json_is(type, "inProgress") ? "inProgress" : "pending");
                free(at.data); free(plain.data); free(id); free(path); free(function);
            }
            free(reply.data);
            free(said.data);
            if ((seen += n) >= MOST) over = true;
        }
        free(cursor);
    }
    buf_say(&all, "COMMIT;");
    buf_add(&all, "", 1);
    ok = ok && (sqlite3_exec(c->shape.here, all.data, NULL, NULL, NULL) == SQLITE_OK || service_fail(r, BQL_ERROR, "", sqlite3_errmsg(c->shape.here)));
    free(all.data);
    return ok;
}

bool convex_lists(Convex *c, const char *sql, Result *r) {
    if ((strcasestr(sql, "_convex_functions") || strcasestr(sql, "_convex_arguments")) && !tell_functions(c, r)) return false;
    bool runs = strcasestr(sql, "_convex_cron_runs");
    if ((runs || strcasestr(sql, "_convex_crons")) && !tell_crons(c, runs, r)) return false;
    if (strcasestr(sql, "_convex_waiting") && !tell_waiting(c, r)) return false;
    return convex_server_lists(c, sql, r);
}

// ---- calling one

static void past_space(const char **p) {
    for (;;) {
        while (isspace((unsigned char)**p)) (*p)++;
        if (!strncmp(*p, "--", 2)) while (**p && **p != '\n') (*p)++;
        else if (!strncmp(*p, "/*", 2)) { const char *end = strstr(*p + 2, "*/"); *p = end ? end + 2 : *p + strlen(*p); }
        else return;
    }
}

// The end of a text in quotes that begins here, behind its last quote.
static const char *past_quotes(const char *p) {
    char mark = *p++;
    while (*p && *p != mark) p += *p == '\\' && p[1] ? 2 : 1;
    return *p ? p + 1 : p;
}

// Splits `call shop:list({ city: "Oslo" }) as { subject: "ann" }` into the name, what is between the brackets, and who
// asks, which is null for nobody. False when it is something else.
static bool call_of(const char *sql, char **name, char **args, char **who) {
    const char *p = sql;
    past_space(&p);
    if (strncasecmp(p, "call", 4) || (!isspace((unsigned char)p[4]) && p[4] != '"')) return false;
    p += 4;
    past_space(&p);
    const char *from = p;
    if (*p == '"') { from = ++p; while (*p && *p != '"') p++; } else while (*p && *p != '(' && *p != ';' && !isspace((unsigned char)*p)) p++;
    *name = copy_bytes((const uint8_t *)from, (size_t)(p - from));
    if (*p == '"') p++;
    past_space(&p);
    const char *end = p + strlen(p);
    while (end > p && (isspace((unsigned char)end[-1]) || end[-1] == ';')) end--;
    *who = NULL;
    if (*p == '(') {
        const char *close = ++p;
        for (int deep = 0; close < end && (deep || *close != ')');) {
            if (*close == '"' || *close == '\'') { close = past_quotes(close); continue; }
            const char *here = close;
            if (!strncmp(close, "//", 2)) while (*close && *close != '\n') close++; else past_space(&close);
            if (close != here) continue;
            deep += (*close == '(' || *close == '{' || *close == '[') - (*close == ')' || *close == '}' || *close == ']');
            close++;
        }
        if (close > end) close = end;
        const char *rest = close < end ? close + 1 : end;
        past_space(&rest);
        if (rest < end && !strncasecmp(rest, "as", 2) && !isalnum((unsigned char)rest[2]) && rest[2] != '_') {
            rest += 2;
            past_space(&rest);
            *who = copy_bytes((const uint8_t *)rest, rest < end ? (size_t)(end - rest) : 0);
            end = close;
        } else if (rest >= end) end = close;
        // Anything else behind the brackets stays, and is refused with the rest.
    }
    *args = copy_bytes((const uint8_t *)p, (size_t)(end - p));
    return true;
}

static const Function *found(Convex *c, const char *name) {
    // What the project itself has comes before the function of a component with the same name.
    for (int pass = 0; pass < 2; pass++)
        for (uint32_t i = 0; i < c->function_count; i++) {
            const Function *f = &c->functions[i];
            if (f->id && !f->path == !pass && (!strcmp(f->name, name) || !strcmp(f->id, name))) return f;
        }
    return NULL;
}

const char *convex_function_id(Convex *c, const char *name, const char **component, Result *r) {
    const Function *f = functions(c, r) ? found(c, name) : NULL;
    *component = f ? f->component : NULL;
    return f ? f->id : NULL;
}

// The same, with the component by its path and the kind as Convex writes it in what it measures.
const char *convex_function_kind(Convex *c, const char *name, const char **path, const char **kind, Result *r) {
    static const char *const as[] = { "Query", "Mutation", "Action", "HttpAction" };
    const Function *f = functions(c, r) ? found(c, name) : NULL;
    // An HTTP action goes by its method and its address.
    for (uint32_t i = 0; !f && i < c->function_count; i++) if (c->functions[i].kind == HTTP && !strcmp(c->functions[i].name, name)) f = &c->functions[i];
    if (!f) return NULL;
    *path = f->path;
    *kind = as[f->kind];
    return f->kind == HTTP ? f->name : f->id;
}

static bool no_function(Convex *c, const char *name, Result *r) {
    char *why = sqlite3_mprintf("There is no function \"%s\" in this deployment.", name), *hint = NULL;
    size_t n = strlen(name);
    for (uint32_t i = 0; !hint && n && i < c->function_count; i++) {
        const Function *f = &c->functions[i];
        size_t m = strlen(f->name);
        if (f->id && ((m > n && f->name[m - n - 1] == ':' && !strcasecmp(f->name + m - n, name)) || !strcasecmp(f->name, name))) hint = sqlite3_mprintf("Did you mean %s?", f->name);
    }
    service_fail(r, BQL_ERROR, "", why ? why : "");
    if (hint) { free(r->hint); r->hint = copy_text(hint); }
    sqlite3_free(why);
    sqlite3_free(hint);
    return false;
}

// How the app says that a field is left out.
static const char left_out[] = "\0unset";

// Takes the last name out again, for a value that is left out.
static void without(Buf *out, size_t start, const char **p) {
    out->len = start;
    past_space(p);
    if (**p == ',') (*p)++;
}

// What only the code of Convex has and JSON has not: `5n`, `Bytes("AAEC")` and `undefined`. True when one of them was here.
static bool own_word(Buf *out, size_t start, const char **p) {
    const char *at = *p, *end = at + (*at == '-');
    size_t digits = strspn(end, "0123456789");
    if (digits && end[digits] == 'n' && !isalnum((unsigned char)end[digits + 1]) && end[digits + 1] != '_') {
        convex_say(out, "{\"$integer\":\"%.*s\"}", (int)(end + digits - at), at);
        *p = end + digits + 1;
        return true;
    }
    if (!strncmp(at, "undefined", 9) && !isalnum((unsigned char)at[9]) && at[9] != '_') { *p = at + 9; without(out, start, p); return true; }
    if (strncmp(at, "Bytes(", 6) || (at[6] != '"' && at[6] != '\'')) return false;
    const char *from = at + 6, *to = past_quotes(from);
    if (*to != ')') return false;
    buf_say(out, "{\"$bytes\":");
    buf_add(out, from, (size_t)(to - from));
    buf_say(out, "}");
    *p = to + 1;
    return true;
}

// Writes the arguments as JSON. The values that somebody filled in come where `?1` stands, each as the type that the
// function wants there, and what is left out goes with its name.
static bool fill_in(Convex *c, Buf *out, const char *p, const Statement *st, Json type, Result *r) {
    enum { DEEP = 40 };
    Json of[DEEP] = { type }, now = type;
    int deep = 0;
    char name[80] = "";
    size_t start = 0;
    while (*p) {
        size_t mark = *p == '?' ? 1 : !strncmp(p, "@num", 4) ? 4 : 0;
        if (mark && isdigit((unsigned char)p[mark])) {
            char *end;
            unsigned long k = strtoul(p + mark, &end, 10) - 1;
            p = end;
            if (k >= st->params) return service_fail(r, BQL_ERROR, "", "A value of this call is missing.");
            const char *v = st->values[k];
            int n = v ? st->sizes ? (int)st->sizes[k] : (int)strlen(v) : 0;
            if (v && n == (int)sizeof left_out - 1 && !memcmp(v, left_out, (size_t)n)) {
                without(out, start, &p);
                continue;
            }
            sqlite3_stmt *one = NULL;
            char why[300] = "";
            Field want = { .name = *name ? name : (char *)"args", .type = now, .holds = now.p ? convex_holds(now) : IS_ANY };
            bool ok = sqlite3_prepare_v2(c->shape.here, "select ?1", -1, &one, NULL) == SQLITE_OK && (v ? sqlite3_bind_text(one, 1, v, n, SQLITE_TRANSIENT) : sqlite3_bind_null(one, 1)) == SQLITE_OK
                && sqlite3_step(one) == SQLITE_ROW && convex_take(out, sqlite3_column_value(one, 0), &want, (Json){ 0 }, why, sizeof why);
            sqlite3_finalize(one);
            if (!ok) return service_fail(r, BQL_ERROR, "", *why ? why : "A value does not fit the function.");
            continue;
        }
        const char *from = p;
        // Comments go away, also those that only SQL has.
        if (!strncmp(p, "//", 2)) { while (*p && *p != '\n') p++; continue; }
        past_space(&p);
        if (p != from) { buf_say(out, " "); continue; }
        if (own_word(out, start, &p)) continue;
        if (*p == '{' || *p == '[') {
            if (deep + 1 < DEEP) { of[deep + 1] = now; deep++; }
            now = *p == '[' ? convex_inner(now, NULL, 0) : (Json){ 0 };
            buf_add(out, p++, 1);
            start = out->len;
            continue;
        }
        if (*p == '}' || *p == ']') { if (deep) deep--; now = of[deep]; }
        if (*p == ',') { buf_add(out, p++, 1); start = out->len; if (deep && !*name) now = convex_inner(of[deep], NULL, 0); continue; }
        // A name, with or without quotes, says which type comes next.
        if (*p == '"' || *p == '\'') p = past_quotes(p); else if (isalpha((unsigned char)*p) || *p == '_' || *p == '$' || (unsigned char)*p >= 0x80) while (isalnum((unsigned char)*p) || *p == '_' || *p == '$' || (unsigned char)*p >= 0x80) p++; else p++;
        buf_add(out, from, (size_t)(p - from));
        const char *next = p;
        past_space(&next);
        if (*next == ':' && p > from + (*from == '"' || *from == '\'' ? 1 : 0) && *from != ':') {
            bool quotes = *from == '"' || *from == '\'';
            size_t n = (size_t)(p - from) - (quotes ? 2 : 0);
            snprintf(name, sizeof name, "%.*s", (int)n, from + quotes);
            now = convex_inner(of[deep], from + quotes, n);
        }
    }
    return true;
}

// Who asks, as Convex wants it behind the key. A text alone is the id of the user.
static bool take_who(Convex *c, const char *typed, const Statement *st, char **out, Result *r) {
    Buf json = { 0 }, code = { 0 };
    sqlite3_stmt *stmt = NULL;
    bool ok = fill_in(c, &json, typed, st, (Json){ 0 }, r);
    if (!ok) { free(json.data); return false; }
    static const char ask[] = "with t(x) as (select case when json_valid(?1, 6) then json(?1) end) select json_patch('{\"issuer\":\"https://bloodql.local\"}', case json_type(x) when 'text' then json_object('subject', x ->> '$') when 'object' then x end) from t where coalesce(x ->> 'subject', x ->> '$') <> '' and json_type(x) in ('text', 'object') and (json_type(x) = 'text' or json_type(x, '$.subject') = 'text')";
    ok = sqlite3_prepare_v2(c->shape.here, ask, -1, &stmt, NULL) == SQLITE_OK && sqlite3_bind_text(stmt, 1, json.data ? json.data : "", (int)json.len, SQLITE_TRANSIENT) == SQLITE_OK && sqlite3_step(stmt) == SQLITE_ROW && sqlite3_column_type(stmt, 0) == SQLITE_TEXT;
    if (ok) {
        buf_room(&code, (size_t)sqlite3_column_bytes(stmt, 0) / 3 * 4 + 5);
        EVP_EncodeBlock((unsigned char *)code.data, sqlite3_column_text(stmt, 0), sqlite3_column_bytes(stmt, 0));
        *out = code.data;
    }
    sqlite3_finalize(stmt);
    free(json.data);
    return ok || service_fail(r, BQL_ERROR, "", "Say who asks with the id of a user, such as call shop:list({}) as { subject: \"ann\" }.");
}

// Turns what somebody typed into arguments that Convex takes. Names need no quotes, as in JavaScript.
static bool take_args(Convex *c, const Function *f, const char *typed, const Statement *st, Buf *out, Result *r) {
    if (!*typed) { buf_say(out, "{}"); buf_add(out, "", 1); return true; }
    sqlite3_stmt *stmt = NULL;
    // A text in quotes holds the object, the way the command line of Convex has it.
    size_t n = strlen(typed);
    Buf inner = { 0 };
    if (n >= 2 && *typed == '\'' && typed[n - 1] == '\'') for (size_t i = 1; i + 1 < n; i++) { buf_add(&inner, typed + i, 1); if (typed[i] == '\'' && typed[i + 1] == '\'') i++; }
    else if (!fill_in(c, &inner, typed, st, f->args, r)) { free(inner.data); return false; }
    if (sqlite3_prepare_v2(c->shape.here, "select json(?)", -1, &stmt, NULL) == SQLITE_OK) sqlite3_bind_text(stmt, 1, inner.data, (int)inner.len, SQLITE_TRANSIENT);
    free(inner.data);
    char why[300] = "";
    bool ok = stmt && sqlite3_step(stmt) == SQLITE_ROW && *(const char *)sqlite3_column_text(stmt, 0) == '{';
    if (!ok) { sqlite3_finalize(stmt); return service_fail(r, BQL_ERROR, "", "The arguments are an object, such as call shop:list({ city: \"Oslo\" })."); }
    Field of = { .name = "args", .type = f->args, .holds = IS_OBJECT };
    ok = convex_take(out, sqlite3_column_value(stmt, 0), &of, (Json){ 0 }, why, sizeof why);
    sqlite3_finalize(stmt);
    buf_add(out, "", 1);
    return ok || service_fail(r, BQL_ERROR, "", *why ? why : "These arguments do not fit the function.");
}

// What the function printed goes where a server says something while it works.
void convex_logs(Convex *c, const Buf *reply) {
    Json list = json_get((Json){ reply->data, reply->data + reply->len }, "logLines");
    if (json_into(&list, '[')) while (json_more(&list, ']')) {
        Json line = json_next(&list);
        char *text = json_string(line);
        if (!text) continue;
        session_note(c->session, !strncmp(text, "[WARN]", 6) || !strncmp(text, "[ERROR]", 7) ? 'w' : 'i', text);
        free(text);
    }
}

// The answer of a function becomes a table, so it looks and pages like any other.
bool convex_rows(Convex *c, Request *q, Json value, Json type, Result *r) {
    Statement rows = { .sql = "select * from temp.\"the answer\"", .expected = -1 };
    bool ok = convex_answer(c, value, type, r) && lite_one(&c->rows, q, &rows, r);
    convex_statement_over(c);
    convex_answered(c);
    return ok;
}

bool convex_called(Convex *c, Request *q, const Statement *st, Result *r, bool *ok) {
    char *name, *typed, *who, *acting = NULL;
    if (!call_of(st->sql, &name, &typed, &who)) return false;
    *ok = false;
    const Function *f = NULL;
    Buf args = { 0 }, reply = { 0 };
    Json value = { 0 };
    if (!strncmp(name, "_convex:", 8)) {
        static const Function none = { .kind = MUTATION };
        if (c->together) { service_fail(r, BQL_ERROR, "", "This takes effect by itself, so it cannot run together with other statements. Nothing was changed."); goto over; }
        if (take_args(c, &none, typed, st, &args, r)) convex_command(c, name, args.data, &reply, r, ok);
        if (*ok) { value = (Json){ reply.data, reply.data + reply.len }; static const char nothing[] = "null"; if (!reply.len || json_kind(value) != '{') value = (Json){ nothing, nothing + 4 }; *ok = convex_rows(c, q, value, (Json){ 0 }, r); }
        goto over;
    }
    if (q->hides) { service_fail(r, BQL_ERROR, "hidden", "Personal data is hidden here, and a function may give back any of it. Show the data first."); goto over; }
    if (!functions(c, r)) goto over;
    f = found(c, name);
    // It may have been put there a moment ago.
    if (!f) { c->listed = false; if (!functions(c, r)) goto over; f = found(c, name); }
    if (!f) { no_function(c, name, r); goto over; }
    if (f->kind != QUERY && c->together) { service_fail(r, BQL_ERROR, "", "A function saves what it changes by itself, so it cannot run together with other statements. Nothing was changed."); goto over; }
    if (!take_args(c, f, typed, st, &args, r) || (who && !take_who(c, who, st, &acting, r))) goto over;
    c->service.acting = acting;
    *ok = convex_call(c, kinds[f->kind], f->id, f->path, args.data, f->kind == QUERY, &reply, &value, r);
    c->service.acting = NULL;
    if (reply.data) convex_logs(c, &reply);
    if (f->kind != QUERY) c->looked = 0;
    if (*ok) {
        *ok = convex_rows(c, q, value, f->returns, r);
    }
over:
    free(args.data);
    free(reply.data);
    free(name);
    free(typed);
    free(who);
    free(acting);
    return true;
}
