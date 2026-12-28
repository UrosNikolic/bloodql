// What a Convex deployment says about itself: its logs, health, variables, usage, history and backups. Each of them is a
// table that can be read in SQL, and what can be done about them are functions that begin with `_convex:`.
#include "convex.h"

#include <ctype.h>
#include <strings.h>
#include <sys/time.h>

enum { MOST_LOGS = 20000 };

static int64_t now_ms(void) {
    struct timeval t;
    gettimeofday(&t, NULL);
    return (int64_t)t.tv_sec * 1000 + t.tv_usec / 1000;
}

double convex_number(Json v) {
    if (!v.p || (*v.p != '-' && !(*v.p >= '0' && *v.p <= '9'))) return 0;
    char text[64];
    size_t n = (size_t)(v.end - v.p);
    if (n >= sizeof text) return 0;
    memcpy(text, v.p, n);
    text[n] = 0;
    return strtod(text, NULL);
}

static bool there(Json v) { return v.p && json_kind(v) != 'n'; }

// A number as SQL, or NULL where there is none.
static void say_number(Buf *out, Json v, double times) { if (there(v)) convex_say(out, "%.17g", convex_number(v) * times); else buf_say(out, "NULL"); }

static bool filled(Convex *c, Buf *all, Result *r) {
    buf_say(all, "COMMIT;");
    buf_add(all, "", 1);
    bool ok = sqlite3_exec(c->shape.here, all->data, NULL, NULL, NULL) == SQLITE_OK || service_fail(r, BQL_ERROR, "", sqlite3_errmsg(c->shape.here));
    if (!ok) sqlite3_exec(c->shape.here, "ROLLBACK", NULL, NULL, NULL);
    free(all->data);
    *all = (Buf){ 0 };
    return ok;
}

// ---- logs

// The function as people call it, and with its component.
static char *function_name(Json path, Json id) {
    char *in = there(path) ? json_string(path) : NULL, *name = json_string(id), *out = name;
    if (name) out = !strcmp(name, "testQuery") ? copy_text("JavaScript query") : convex_short_name(name, in && *in ? in : NULL);
    free(in);
    if (out != name) free(name);
    return out;
}

// Lines come as texts, or as parts with a level for programs of Convex.
static void say_lines(Buf *out, Json list) {
    if (json_into(&list, '[')) while (json_more(&list, ']')) {
        Json one = json_next(&list);
        char *text = json_string(json_kind(one) == '"' ? one : json_get(one, "messages"));
        if (!text) continue;
        if (out->len) buf_say(out, "\n");
        buf_say(out, text);
        free(text);
    }
    buf_add(out, "", 1);
}

static void one_log(Buf *all, Json e) {
    static const char *const names[] = { "kind", "udfType", "componentPath", "identifier", "logLines", "timestamp", "cachedResult", "caller", "executionTime", "error", "requestId", "executionId", "returnBytes", "willRetry",
        "executionTimestamp", "usageStats", "identityType" };
    static const char *const used[] = { "databaseReadDocuments", "databaseWriteDocuments", "databaseReadBytes", "databaseWriteBytes" };
    Json f[17], u[4] = { 0 };
    if (!json_fields(&e, names, f, 17)) return;
    if (there(f[15])) json_fields(&f[15], used, u, 4);
    Buf lines = { 0 }, numbers = { 0 };
    say_lines(&lines, f[4]);
    bool going = json_is(f[0], "Progress"), failed = there(f[9]);
    char *name = function_name(f[2], f[3]), *type = json_string(f[1]), *caller = there(f[7]) ? json_string(f[7]) : NULL, *error = failed ? json_string(f[9]) : NULL, *request = json_string(f[10]), *run = json_string(f[11]);
    for (char *p = type; p && *p; p++) *p |= 32;
    static const struct { const char *is, *say; } callers[] = { { "HttpApi", "web" }, { "HttpEndpoint", "web address" }, { "SyncWorker", "app" }, { "Cron", "cron" }, { "Scheduler", "schedule" }, { "Tester", "dashboard" }, { "Action", "action" } };
    const char *who = caller;
    for (size_t i = 0; caller && i < sizeof callers / sizeof *callers; i++) if (!strcmp(caller, callers[i].is)) who = callers[i].say;
    // The place of a mistake that BloodQL asks for in a query in JavaScript is nothing to read.
    if (error && strstr(error, " @@")) { char *from = strstr(error, " @@"), *to = strstr(from + 3, "@@"); if (to) memmove(from, to + 2, strlen(to + 2) + 1); }
    if (error) { size_t n = strlen(error); while (n && error[n - 1] == '\n') error[--n] = 0; }
    // One that still runs is told again when it is over.
    if (!going) convex_sql(all, "DELETE FROM _convex_logs WHERE run = %Q AND result = 'running';\n", run);
    convex_sql(all, "INSERT INTO _convex_logs SELECT ");
    // What came from the cache tells when it was worked out first, and not when somebody asked.
    say_number(&numbers, there(f[14]) && json_kind(f[6]) != 't' ? f[14] : f[5], 1000);
    convex_say(all, "cast(round(%.*s) as integer)", (int)numbers.len, numbers.data);
    buf_say(all, ", ");
    say_number(all, f[5], 1000);
    numbers.len = 0;
    say_number(&numbers, f[8], 1000);
    buf_add(&numbers, "", 1);
    convex_sql(all, ", %Q, %Q, %Q, %Q, %s, %d, %Q, %Q, ", name, type, who, going ? "running" : failed ? "failed" : "done", numbers.data, json_kind(f[6]) == 't', lines.data && *lines.data ? lines.data : NULL, error);
    for (int i = 0; i < 4; i++) { say_number(all, u[i], 1); buf_say(all, ", "); }
    say_number(all, f[12], 1);
    convex_sql(all, ", %d, %Q, %Q WHERE NOT EXISTS (SELECT 1 FROM _convex_logs WHERE run = %Q AND result <> 'running');\n", json_kind(f[13]) == 't', request, run, going ? "" : run);
    free(lines.data); free(numbers.data); free(name); free(type); free(caller); free(error); free(request); free(run);
}

static bool tell_logs(Convex *c, Result *r) {
    Buf all = { 0 }, reply = { 0 };
    char path[90];
    // Convex waits up to a minute for something new. The last line that was seen comes again, so the answer is there at once.
    snprintf(path, sizeof path, "/api/stream_function_logs?cursor=%.3f", c->log_cursor > 2 ? c->log_cursor - 1 : 0);
    // Without a single line it still waits, and that means that there is none.
    c->service.brief = convex_in_cloud(c) ? 3 : 1;
    bool ok = convex_send(c, path, NULL, true, &reply, r);
    c->service.brief = 0;
    if (!ok && !c->service.web.code && !service_stopped(c->session)) { free(r->error); r->error = NULL; r->status = 0; reply.len = 0; ok = true; }
    if (!ok) { free(reply.data); return false; }
    Json list = { 0 };
    if (reply.len) {
        Json whole = { reply.data, reply.data + reply.len };
        list = json_get(whole, "entries");
        double at = convex_number(json_get(whole, "newCursor"));
        if (at > c->log_cursor) c->log_cursor = at;
    }
    buf_say(&all, "BEGIN;CREATE TEMP TABLE IF NOT EXISTS _convex_logs (at, ended, function, type, caller, result, took, cached, lines, error, read_documents, written_documents, read_bytes, written_bytes, returned_bytes, retried, request, run);\n"
                  "CREATE INDEX IF NOT EXISTS temp._convex_logs_run ON _convex_logs (run);\n");
    if (list.p && json_into(&list, '[')) while (json_more(&list, ']')) one_log(&all, json_next(&list));
    convex_say(&all, "DELETE FROM _convex_logs WHERE rowid <= (SELECT max(rowid) FROM _convex_logs) - %d;\n", MOST_LOGS);
    free(reply.data);
    return filled(c, &all, r);
}

// ---- health

static void one_line(Buf *all, const char *measure, const char *name, Json list, double times) {
    if (json_into(&list, '[')) while (json_more(&list, ']')) {
        Json pair = json_next(&list), at = { 0 }, value = { 0 };
        if (json_into(&pair, '[')) { if (json_more(&pair, ']')) at = json_next(&pair); if (json_more(&pair, ']')) value = json_next(&pair); }
        convex_sql(all, "INSERT INTO _convex_health VALUES (%Q, %Q, ", measure, name);
        convex_say(all, "%.0f, ", convex_number(json_get(at, "secs_since_epoch")) * 1000);
        say_number(all, value, times);
        buf_say(all, ");\n");
    }
}

// The last hour, in minutes, the way Convex wants to be asked.
static void say_window(Buf *out) {
    long long end = now_ms() / 1000;
    convex_say(out, "window=%%7B%%22start%%22%%3A%%7B%%22secs_since_epoch%%22%%3A%lld%%2C%%22nanos_since_epoch%%22%%3A0%%7D%%2C%%22end%%22%%3A%%7B%%22secs_since_epoch%%22%%3A%lld%%2C%%22nanos_since_epoch%%22%%3A0%%7D%%2C%%22num_buckets%%22%%3A60%%7D",
               end - 3600, end);
}

static void say_escaped(Buf *out, const char *text) {
    for (const unsigned char *p = (const unsigned char *)text; *p; p++) if (isalnum(*p) || strchr("-_.~", *p)) buf_add(out, (const char *)p, 1); else convex_say(out, "%%%02X", *p);
}

// The name in `name = 'shop:list'`, for whoever asks about one function. Null when nobody does.
static char *named_one(const char *sql) {
    for (const char *p = sql; (p = strcasestr(p, "name")); p += 4) {
        const char *at = p + 4;
        while (isspace((unsigned char)*at)) at++;
        if (*at++ != '=') continue;
        while (isspace((unsigned char)*at)) at++;
        if (*at++ != '\'') continue;
        Buf name = { 0 };
        for (; *at; at++) { if (*at == '\'' && *++at != '\'') break; buf_add(&name, at, 1); }
        buf_add(&name, "", 1);
        return name.data;
    }
    return NULL;
}

// What one function did. False without an error when no function has the name. Convex counts rows of a table as well, but
// without those that queries read, which would mislead more than it says.
static bool tell_one(Convex *c, const char *name, Buf *all, bool *ok, Result *r) {
    static const struct { const char *measure, *path; double times; } all_of[] = {
        { "calls", "udf_rate?metric=invocations&", 60 }, { "errors", "udf_rate?metric=errors&", 60 }, { "cached", "cache_hit_percentage?", 1 }, { "took", "latency_percentiles?percentiles=%5B50%2C95%2C99%5D&", 1000 },
    };
    const char *path = NULL, *kind = NULL, *id = convex_function_kind(c, name, &path, &kind, r);
    if (r->status) { *ok = false; return true; }
    if (!id) return false;
    for (size_t i = 0; *ok && i < sizeof all_of / sizeof *all_of; i++) {
        bool took = !strcmp(all_of[i].measure, "took");
        // Only queries have a cache.
        if (!strcmp(all_of[i].measure, "cached") && strcmp(kind, "Query")) continue;
        Buf ask = { 0 }, reply = { 0 };
        convex_say(&ask, "/api/app_metrics/%sudfType=%s&udfPath=", all_of[i].path, kind);
        say_escaped(&ask, id);
        if (path) { buf_say(&ask, "&componentPath="); say_escaped(&ask, path); }
        buf_say(&ask, "&");
        say_window(&ask);
        buf_add(&ask, "", 1);
        *ok = convex_send(c, ask.data, NULL, true, &reply, r);
        Json v = { reply.data, reply.data + reply.len };
        if (*ok && !took) one_line(all, all_of[i].measure, name, v, all_of[i].times);
        else if (*ok && json_into(&v, '[')) while (json_more(&v, ']')) {
            Json pair = json_next(&v);
            char part[24];
            if (!json_into(&pair, '[') || !json_more(&pair, ']')) break;
            snprintf(part, sizeof part, "took%.0f", convex_number(json_next(&pair)));
            if (json_more(&pair, ']')) one_line(all, part, name, json_next(&pair), all_of[i].times);
        }
        free(ask.data);
        free(reply.data);
    }
    return true;
}

static bool tell_health(Convex *c, const char *sql, Result *r) {
    // `whole` is one line, `top` has one for each of the functions that say the most, and `named` gives each its name.
    enum { WHOLE, TOP, NAMED, SERIES };
    static const struct { const char *measure, *path; int shape; } all_of[] = {
        { "calls", "function_call_count_top_k", TOP }, { "failed", "failure_percentage_top_k", TOP }, { "cached", "cache_hit_percentage_top_k", TOP }, { "reruns", "subscription_invalidations_top_k", TOP },
        { "delay", "scheduled_job_lag", WHOLE }, { "listeners", "active_subscriptions", SERIES }, { "running", "function_concurrency", NAMED },
    };
    size_t n = sizeof all_of / sizeof *all_of;
    // Who asks for some of it by name gets only that, which is quicker.
    bool named = false, ok = true;
    char word[24];
    for (size_t i = 0; i < n; i++) { snprintf(word, sizeof word, "'%s'", all_of[i].measure); if (strstr(sql, word)) named = true; }
    Buf all = { 0 };
    buf_say(&all, "DROP TABLE IF EXISTS _convex_health;BEGIN;CREATE TEMP TABLE _convex_health (measure, name, at, value);\n");
    char *one = named_one(sql);
    bool told = one && tell_one(c, one, &all, &ok, r);
    free(one);
    for (size_t i = 0; ok && !told && i < n; i++) {
        snprintf(word, sizeof word, "'%s'", all_of[i].measure);
        if (named && !strstr(sql, word)) continue;
        Buf reply = { 0 }, ask = { 0 };
        convex_say(&ask, "/api/app_metrics/%s?%s", all_of[i].path, all_of[i].shape == TOP ? "k=12&" : "");
        say_window(&ask);
        buf_add(&ask, "", 1);
        ok = convex_send(c, ask.data, NULL, true, &reply, r);
        free(ask.data);
        Json v = { reply.data, reply.data + reply.len };
        if (!ok) ;
        else if (all_of[i].shape == WHOLE) one_line(&all, all_of[i].measure, "", v, 1);
        else if (all_of[i].shape == SERIES) one_line(&all, all_of[i].measure, "", json_get(v, "timeseries"), 1);
        else if (json_into(&v, all_of[i].shape == TOP ? '[' : '{')) while (json_more(&v, all_of[i].shape == TOP ? ']' : '}')) {
            Json one = json_next(&v), list = { 0 };
            if (all_of[i].shape == TOP) { if (!json_into(&one, '[') || !json_more(&one, ']')) break; Json name = json_next(&one); if (json_more(&one, ']')) list = json_next(&one); one = name; }
            else list = json_next(&v);
            char *id = json_string(one), *name = NULL;
            if (!id) continue;
            if (all_of[i].shape == TOP && !strcmp(all_of[i].measure, "reruns") && strrchr(id, ':')) {
                // Such as `shop.js:list:customers`, which is a function and the table that changed.
                char *table = strrchr(id, ':');
                // What Convex keeps for itself is nothing that anybody can change.
                if (table[1] == '_' && strcmp(table, ":_storage") && strcmp(table, ":_scheduled_functions")) { free(id); continue; }
                *table = 0;
                char *function = convex_short_name(id, NULL);
                Buf t = { 0 };
                convex_say(&t, "%s, %s", function, table + 1);
                buf_add(&t, "", 1);
                free(function);
                name = t.data;
            } else if (all_of[i].shape == TOP) name = !strcmp(id, "_rest") ? copy_text("everything else") : !strcmp(id, "testQuery.js:default") ? copy_text("JavaScript query") : convex_short_name(id, NULL);
            else {
                // Such as `outstanding_functions:isolate:Mutation:queued`.
                char *kind = strstr(id, "isolate:"), *state = strrchr(id, ':');
                if (kind && state && state > kind + 8) { *state = 0; Buf t = { 0 }; convex_say(&t, "%s, %s", kind + 8, state + 1); if (*t.data >= 'A' && *t.data <= 'Z') *t.data |= 32; buf_add(&t, "", 1); name = t.data; } else name = copy_text(id);
            }
            one_line(&all, all_of[i].measure, name, list, 1);
            free(name);
            free(id);
        }
        free(reply.data);
    }
    if (!ok) { free(all.data); return false; }
    return filled(c, &all, r);
}

// ---- variables, usage, the deployment and its key

static bool tell_variables(Convex *c, Result *r) {
    Buf all = { 0 }, reply = { 0 };
    if (!convex_send(c, "/api/v1/environment_variables", NULL, true, &reply, r)) { free(reply.data); return false; }
    buf_say(&all, "DROP TABLE IF EXISTS _convex_variables;DROP TABLE IF EXISTS _convex_variable_names;BEGIN;CREATE TEMP TABLE _convex_variables (name, value, secret);CREATE TEMP TABLE _convex_variable_names (name, secret);\n");
    Json list = json_get((Json){ reply.data, reply.data + reply.len }, "items");
    if (json_into(&list, '[')) while (json_more(&list, ']')) {
        static const char *const names[] = { "name", "value", "secret" };
        Json one = json_next(&list), f[3];
        if (!json_fields(&one, names, f, 3)) break;
        char *name = json_string(f[0]), *value = there(f[1]) ? json_string(f[1]) : NULL;
        bool secret = json_kind(f[2]) == 't' || !value;
        convex_sql(&all, "INSERT INTO _convex_variables VALUES (%Q, %Q, %d);INSERT INTO _convex_variable_names VALUES (%Q, %d);\n", name, value, secret, name, secret);
        if (value) OPENSSL_cleanse(value, strlen(value));
        free(name);
        free(value);
    }
    free(reply.data);
    return filled(c, &all, r);
}

static bool tell_usage(Convex *c, Result *r) {
    static const struct { const char *is, *say; } words[] = { { "functionCalls", "Function calls" }, { "databaseIoGb", "Database reads and writes" }, { "dataEgressGb", "Data sent out" }, { "queryMutationComputeGbHours", "Computing of queries and mutations" },
        { "actionComputeConvexGbHours", "Computing of actions" }, { "actionComputeNodeJsGbHours", "Computing of Node.js actions" }, { "actionComputeCpuGbHours", "Processor time of actions" }, { "searchQueryGb", "Search" }, { "aiGatewayCostDollars", "AI gateway" } };
    Buf all = { 0 }, reply = { 0 };
    if (!convex_send(c, "/api/v1/get_current_usage", NULL, true, &reply, r)) { free(reply.data); return false; }
    buf_say(&all, "DROP TABLE IF EXISTS _convex_usage;BEGIN;CREATE TEMP TABLE _convex_usage (measure, unit, today, this_month);\n");
    Json list = json_get((Json){ reply.data, reply.data + reply.len }, "metrics");
    if (json_into(&list, '{')) while (json_more(&list, '}')) {
        Json key = json_next(&list), one = json_next(&list), used = json_get(one, "usage");
        char *name = json_string(key), *unit = json_string(json_get(one, "unit"));
        const char *say = name;
        for (size_t i = 0; name && i < sizeof words / sizeof *words; i++) if (!strcmp(name, words[i].is)) say = words[i].say;
        convex_sql(&all, "INSERT INTO _convex_usage VALUES (%Q, %Q, ", say, unit);
        say_number(&all, json_get(used, "current_day"), 1);
        buf_say(&all, ", ");
        say_number(&all, json_get(used, "current_month"), 1);
        buf_say(&all, ");\n");
        free(name);
        free(unit);
    }
    free(reply.data);
    return filled(c, &all, r);
}

static bool tell_deployment(Convex *c, Result *r) {
    Buf all = { 0 }, reply = { 0 };
    if (!convex_send(c, "/api/v1/deployment_info", NULL, true, &reply, r)) { free(reply.data); return false; }
    Json v = { reply.data, reply.data + reply.len };
    buf_say(&all, "DROP TABLE IF EXISTS _convex_deployment;BEGIN;CREATE TEMP TABLE _convex_deployment (name, value);\n");
    static const char *const shown[][2] = { { "projectName", "Project" }, { "deploymentType", "Kind" }, { "reference", "Deployment" }, { "kind", "Runs on" } };
    for (size_t i = 0; i < sizeof shown / sizeof *shown; i++) {
        char *text = json_string(json_get(v, shown[i][0]));
        if (text) convex_sql(&all, "INSERT INTO _convex_deployment VALUES (%Q, %Q);\n", shown[i][1], !strcmp(text, "selfHosted") ? "Your own server" : !strcmp(text, "cloud") ? "Convex Cloud" : text);
        free(text);
    }
    if (*c->version) convex_sql(&all, "INSERT INTO _convex_deployment VALUES ('Version of Convex', %Q);\n", c->version);
    Buf state = { 0 };
    Json now;
    bool ok = convex_call(c, "query", "_system/frontend/deploymentState:deploymentState", NULL, "{}", true, &state, &now, r);
    if (ok) { char *word = json_string(json_get(now, "state")); convex_sql(&all, "INSERT INTO _convex_deployment VALUES ('State', %Q);\n", word); free(word); }
    free(state.data);
    free(reply.data);
    if (!ok) { free(all.data); return false; }
    return filled(c, &all, r);
}

// What the deploy key may do. A server of your own names nothing for a key that may do everything.
static bool tell_rights(Convex *c, Result *r) {
    Buf all = { 0 }, key = { 0 };
    if (!convex_send(c, "/api/check_admin_key", NULL, true, &key, r)) { free(key.data); return false; }
    Json list = json_get((Json){ key.data, key.data + key.len }, "allowedOps");
    buf_say(&all, "DROP TABLE IF EXISTS _convex_rights;BEGIN;CREATE TEMP TABLE _convex_rights (may);\n");
    if (json_into(&list, '[')) while (json_more(&list, ']')) { char *one = json_string(json_next(&list)); convex_sql(&all, "INSERT INTO _convex_rights VALUES (%Q);\n", one); free(one); }
    free(key.data);
    return filled(c, &all, r);
}

// ---- history

static bool tell_history(Convex *c, Result *r) {
    Buf all = { 0 };
    int64_t days = 90;
    char *cursor = NULL;
    buf_say(&all, "DROP TABLE IF EXISTS _convex_history;BEGIN;CREATE TEMP TABLE _convex_history (at, action, who, details, address, program);\n");
    bool ok = true;
    for (int page = 0; ok && page < 20; page++) {
        Buf path = { 0 }, reply = { 0 };
        convex_say(&path, "/api/v1/list_audit_log_events?limit=100&from=%lld", (long long)(now_ms() - days * 86400000 + 60000));
        if (cursor) convex_say(&path, "&cursor=%s", cursor);
        buf_add(&path, "", 1);
        ok = convex_send(c, path.data, NULL, true, &reply, r);
        free(path.data);
        free(cursor);
        cursor = NULL;
        if (!ok) {
            // How far back it goes depends on the plan.
            const char *last = r->error ? strstr(r->error, "for the last ") : NULL;
            long most = last ? strtol(last + 13, NULL, 10) : -1;
            free(reply.data);
            if (page == 0 && most > 0 && most < days) { days = most; free(r->error); r->error = NULL; r->status = 0; free(r->hint); r->hint = NULL; ok = true; continue; }
            if (most == 0 || (r->error && strstr(r->error, "not available on your current plan"))) { free(r->hint); r->hint = NULL; service_fail(r, BQL_ERROR, convex_in_cloud(c) ? "plan" : "alone", convex_in_cloud(c) ? "The plan of this project keeps no history. Convex has it for paid plans." : "Convex keeps a history of changes only in its cloud."); }
            free(all.data);
            return false;
        }
        Json v = { reply.data, reply.data + reply.len }, list = json_get(v, "items"), next = json_get(json_get(v, "pagination"), "nextCursor");
        if (json_into(&list, '[')) while (json_more(&list, ']')) {
            static const char *const names[] = { "actor", "action", "createTime", "metadata", "clientIp", "clientUserAgent" };
            Json one = json_next(&list), f[6];
            if (!json_fields(&one, names, f, 6)) break;
            char *who = json_string(json_get(f[0], "email")), *action = json_string(f[1]), *ip = there(f[4]) ? json_string(f[4]) : NULL, *agent = there(f[5]) ? json_string(f[5]) : NULL;
            if (!who) who = json_string(json_get(f[0], "name"));
            if (!who) who = json_string(json_get(f[0], "kind"));
            char *details = there(f[3]) ? copy_bytes((const uint8_t *)f[3].p, (size_t)(f[3].end - f[3].p)) : NULL;
            convex_sql(&all, "INSERT INTO _convex_history VALUES (%lld, %Q, %Q, %Q, %Q, %Q);\n", (long long)convex_number(f[2]), action, who, details, ip, agent);
            free(who); free(action); free(ip); free(agent); free(details);
        }
        if (there(next)) cursor = json_string(next);
        free(reply.data);
        if (!cursor) break;
    }
    free(cursor);
    if (!ok) { free(all.data); return false; }
    return filled(c, &all, r);
}

// ---- backups

static bool tell_backups(Convex *c, Result *r) {
    Buf all = { 0 }, reply = { 0 };
    if (!convex_send(c, "/api/v1/backups?limit=100", NULL, true, &reply, r)) { free(reply.data); return false; }
    buf_say(&all, "DROP TABLE IF EXISTS _convex_backups;BEGIN;CREATE TEMP TABLE _convex_backups (id, state, made, done, until, bytes, files, progress);\n");
    Json list = json_get((Json){ reply.data, reply.data + reply.len }, "backups");
    if (json_into(&list, '[')) while (json_more(&list, ']')) {
        static const char *const names[] = { "id", "state", "requestedTime", "completedTime", "expirationTime", "sizeBytes", "includeStorage", "progressMessage", "failedTime", "canceledTime", "status" };
        Json one = json_next(&list), f[11];
        if (!json_fields(&one, names, f, 11)) break;
        char *id = json_string(f[0]), *state = json_string(there(f[1]) ? f[1] : f[10]), *progress = there(f[7]) ? json_string(f[7]) : NULL;
        static const char *const own[][2] = { { "requested", "waiting" }, { "inProgress", "running" }, { "complete", "ready" } };
        const char *say = state;
        for (size_t i = 0; state && i < sizeof own / sizeof *own; i++) if (!strcmp(state, own[i][0])) say = own[i][1];
        convex_sql(&all, "INSERT INTO _convex_backups VALUES (%Q, %Q, ", id, say);
        say_number(&all, f[2], 1); buf_say(&all, ", ");
        say_number(&all, there(f[3]) ? f[3] : there(f[8]) ? f[8] : f[9], 1); buf_say(&all, ", ");
        say_number(&all, f[4], 1); buf_say(&all, ", ");
        say_number(&all, f[5], 1);
        convex_sql(&all, ", %d, %Q);\n", json_kind(f[6]) == 't', progress);
        free(id); free(state); free(progress);
    }
    free(reply.data);
    return filled(c, &all, r);
}

// The one plan by which Convex makes backups by itself, or no row.
static bool tell_schedule(Convex *c, Result *r) {
    static const char *const names[] = { "frequency", "dayOfWeek", "hourUtc", "minuteUtc", "expirationDeltaSecs", "includeStorage", "nextRun" };
    Buf all = { 0 }, reply = { 0 };
    if (!convex_send(c, "/api/v1/backups/schedule", NULL, true, &reply, r)) { free(reply.data); return false; }
    buf_say(&all, "DROP TABLE IF EXISTS _convex_backup_schedule;BEGIN;CREATE TEMP TABLE _convex_backup_schedule (every, at, days, files, next_run);\n");
    Json one = { reply.data, reply.data + reply.len }, f[7];
    if (json_kind(one) == '{' && json_fields(&one, names, f, 7)) {
        char *day = there(f[1]) ? json_string(f[1]) : NULL;
        convex_sql(&all, "INSERT INTO _convex_backup_schedule VALUES (%Q, '%02d:%02d', %lld, %d, ", day ? day : "day", (int)convex_number(f[2]), (int)convex_number(f[3]), (long long)convex_number(f[4]) / 86400, json_kind(f[5]) == 't');
        say_number(&all, f[6], 1);
        buf_say(&all, ");\n");
        free(day);
    }
    free(reply.data);
    return filled(c, &all, r);
}

bool convex_server_lists(Convex *c, const char *sql, Result *r) {
    if (strcasestr(sql, "_convex_logs") && !tell_logs(c, r)) return false;
    if (strcasestr(sql, "_convex_health") && !tell_health(c, sql, r)) return false;
    if (strcasestr(sql, "_convex_variable") && !tell_variables(c, r)) return false;
    if (strcasestr(sql, "_convex_usage") && !tell_usage(c, r)) return false;
    if (strcasestr(sql, "_convex_deployment") && !tell_deployment(c, r)) return false;
    if (strcasestr(sql, "_convex_rights") && !tell_rights(c, r)) return false;
    if (strcasestr(sql, "_convex_history") && !tell_history(c, r)) return false;
    if (strcasestr(sql, "_convex_backup_schedule") && !tell_schedule(c, r)) return false;
    return !strcasestr(sql, "_convex_backups") || tell_backups(c, r);
}

// ---- what can be done

// Sends one request with the method that it needs. What comes back is a row, or nothing.
static bool act(Convex *c, const char *method, const char *path, const char *body, Buf *reply, Result *r) {
    c->service.web.method = method;
    bool ok = convex_send(c, path, body, false, reply, r);
    c->service.web.method = NULL;
    if (!ok && r->error && strstr(r->error, "Backup entitlement")) { free(r->hint); r->hint = NULL; service_fail(r, BQL_ERROR, "plan", "Convex makes backups only in its cloud. Export the tables to keep a copy of a server of your own."); }
    return ok;
}

// A text argument that has to be there.
static char *needed(Json args, const char *name, Result *r) {
    char *text = json_string(json_get(args, name));
    if (text && *text) return text;
    free(text);
    char why[120];
    snprintf(why, sizeof why, "Say which one, such as { %s: \"…\" }.", name);
    service_fail(r, BQL_ERROR, "", why);
    return NULL;
}

// Only letters and digits, so an id can never lead to another address.
static bool plain_id(const char *id) { size_t n = strspn(id, "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_-"); return n && !id[n]; }

static bool set_variable(Convex *c, Json args, bool gone, Buf *reply, Result *r) {
    char *name = needed(args, "name", r), *value = gone ? NULL : json_string(json_get(args, "value"));
    if (!name) return false;
    if (!gone && !value) { free(name); return service_fail(r, BQL_ERROR, "", "Say which value, such as { name: \"KEY\", value: \"…\" }."); }
    Buf body = { 0 };
    buf_say(&body, "{\"changes\":[{\"name\":");
    convex_text(&body, name);
    buf_say(&body, ",\"value\":");
    if (gone) buf_say(&body, "null"); else convex_text(&body, value);
    Json secret = json_get(args, "secret");
    if (!gone && there(secret)) buf_say(&body, json_kind(secret) == 't' ? ",\"secret\":true" : ",\"secret\":false");
    buf_say(&body, "}],\"dryRun\":false}");
    buf_add(&body, "", 1);
    bool ok = act(c, "PATCH ", "/api/v1/environment_variables", body.data, reply, r);
    OPENSSL_cleanse(body.data, body.len);
    if (value) OPENSSL_cleanse(value, strlen(value));
    free(body.data);
    free(name);
    free(value);
    reply->len = 0;
    return ok;
}

static bool on_backup(Convex *c, Json args, const char *method, const char *what, Buf *reply, Result *r) {
    char *id = needed(args, "id", r), path[200];
    if (!id) return false;
    bool ok = plain_id(id) && strlen(id) < 100;
    if (ok) { snprintf(path, sizeof path, "/api/v1/backups/%s%s", id, what); ok = act(c, method, path, *what ? "{}" : NULL, reply, r); } else service_fail(r, BQL_ERROR, "", "This is no id of a backup.");
    free(id);
    return ok;
}

bool convex_command(Convex *c, const char *name, const char *typed, Buf *reply, Result *r, bool *ok) {
    if (strncmp(name, "_convex:", 8)) return false;
    name += 8;
    Json args = { typed, typed + strlen(typed) };
    if (convex_file_command(c, name, args, reply, r, ok) || convex_restore_command(c, name, args, reply, r, ok)) return true;
    if (!strcmp(name, "set_variable")) *ok = set_variable(c, args, false, reply, r);
    else if (!strcmp(name, "remove_variable")) *ok = set_variable(c, args, true, reply, r);
    else if (!strcmp(name, "pause")) *ok = act(c, "POST ", "/api/v1/pause_deployment", "{}", reply, r);
    else if (!strcmp(name, "resume")) *ok = act(c, "POST ", "/api/v1/unpause_deployment", "{}", reply, r);
    else if (!strcmp(name, "make_backup")) *ok = act(c, "POST ", "/api/v1/backups/request", json_kind(json_get(args, "files")) == 'f' ? "{\"includeStorage\":false}" : "{\"includeStorage\":true}", reply, r);
    else if (!strcmp(name, "stop_backup")) *ok = on_backup(c, args, "POST ", "/cancel", reply, r);
    else if (!strcmp(name, "delete_backup")) *ok = on_backup(c, args, "DELETE ", "", reply, r);
    else if (!strcmp(name, "cancel_run")) {
        char *id = needed(args, "id", r);
        *ok = id != NULL;
        if (id) {
            Buf body = { 0 };
            buf_say(&body, "{\"id\":");
            convex_text(&body, id);
            char *of = json_string(json_get(args, "component"));
            if (of && *of) {
                const Place *p = NULL;
                for (uint32_t i = 0; i < c->place_count; i++) if (!strcmp(c->places[i].path, of)) p = &c->places[i];
                if (p) { buf_say(&body, ",\"componentId\":"); convex_text(&body, p->id); } else *ok = service_fail(r, BQL_ERROR, "", "This deployment has no component with this name.");
            }
            buf_say(&body, "}");
            buf_add(&body, "", 1);
            *ok = *ok && act(c, "POST ", "/api/cancel_job", body.data, reply, r);
            free(body.data);
            free(of);
            free(id);
        }
    } else if (!strcmp(name, "cancel_scheduled")) {
        // Without a name Convex would cancel everything that is scheduled, so there has to be one.
        char *of = needed(args, "function", r);
        const char *component = NULL, *id = of ? convex_function_id(c, of, &component, r) : NULL;
        *ok = id != NULL;
        if (id) {
            Buf body = { 0 };
            buf_say(&body, "{\"udfPath\":");
            convex_text(&body, id);
            if (component) { buf_say(&body, ",\"componentId\":"); convex_text(&body, component); }
            buf_say(&body, "}");
            buf_add(&body, "", 1);
            *ok = act(c, "POST ", "/api/cancel_all_jobs", body.data, reply, r);
            free(body.data);
        } else if (of && !r->error) service_fail(r, BQL_ERROR, "", "There is no function with this name.");
        free(of);
    } else *ok = service_fail(r, BQL_ERROR, "", "BloodQL knows _convex:set_variable, remove_variable, pause, resume, make_backup, stop_backup, delete_backup, save_backup, read_backup, restore_backup, forget_restore, schedule_backups, unschedule_backups, save_file, add_file, cancel_run and cancel_scheduled.");
    return true;
}
