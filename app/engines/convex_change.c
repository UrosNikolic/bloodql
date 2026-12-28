// What changes in Convex. See `convex.h`.
#include "convex.h"

#include <stdio.h>
#include <stdlib.h>

// How many documents Convex takes in one go, and how much of them at once.
enum { TOGETHER = 4096, HEAVY = 8 << 20 };

void convex_undo(Convex *c) {
    for (uint32_t i = 0; i < c->change_count; i++) { free(c->changes[i].id); free(c->changes[i].body); }
    c->change_count = 0;
}

static void note(Convex *c, Change one) {
    if (c->change_count == c->change_room) {
        c->change_room = c->change_room ? c->change_room * 2 : 64;
        c->changes = realloc(c->changes, c->change_room * sizeof *c->changes);
        if (!c->changes) abort();
    }
    c->changes[c->change_count++] = one;
}

static bool is_unset(sqlite3_value *v) { return sqlite3_value_type(v) == SQLITE_TEXT && !strcmp((const char *)sqlite3_value_text(v), convex_missing); }

bool convex_change(Convex *c, Table *t, int count, sqlite3_value **args, Result *r) {
    char why[400];
    if (c->reading) return service_fail(r, BQL_ERROR, "8", "This connection only reads right now, so nothing was changed.");
    if (t->system && count > 1) return service_fail(r, BQL_ERROR, "", t->files ? "Convex keeps this table itself. A file can be deleted, and nothing else in here changes." : "Convex keeps this table itself. Deleting a row cancels the function, and nothing else in here changes.");
    bool fresh = sqlite3_value_type(args[0]) == SQLITE_NULL;
    const char *id = fresh ? NULL : (const char *)sqlite3_value_text(args[0]);
    if (count == 1 && t->system && !t->files) {
        Json kind = json_get(json_get(convex_old(c, id), "state"), "kind");
        if (kind.p && !json_is(kind, "pending") && !json_is(kind, "inProgress")) return service_fail(r, BQL_ERROR, "", "This function has run already, so there is nothing to cancel. Convex forgets it after seven days.");
    }
    if (count == 1) { note(c, (Change){ CHANGE_DELETE, t, copy_text(id), NULL }); return true; }
    Json old = fresh ? (Json){ 0 } : convex_old(c, id);
    Buf body = { 0 };
    bool first = true, ok = true;
    buf_say(&body, "{");
    for (uint32_t i = 0; ok && i < t->count; i++) {
        sqlite3_value *v = args[2 + i];
        const Field *f = &t->fields[i];
        bool null = sqlite3_value_type(v) == SQLITE_NULL, away = is_unset(v);
        if (sqlite3_value_nochange(v)) continue;
        if (fresh && null && (f->optional || *f->name == '_' || !(f->holds & IS_NULL))) continue;
        if (fresh && away) continue;
        if (*f->name == '_') {
            snprintf(why, sizeof why, "Convex sets %s by itself, so it cannot be %s.", f->name, fresh ? "chosen" : "changed");
            ok = service_fail(r, BQL_ERROR, "", why);
            break;
        }
        if (!first) buf_say(&body, ",");
        first = false;
        convex_text(&body, f->name);
        buf_say(&body, ":");
        // A null in a field that has none takes the field out of the document.
        if (away || (null && f->optional && !(f->holds & IS_NULL))) convex_text(&body, convex_missing);
        else if (!convex_take(&body, v, f, json_get(old, f->name), why, sizeof why)) ok = service_fail(r, BQL_ERROR, "", why);
    }
    buf_say(&body, "}");
    buf_add(&body, "", 1);
    if (!ok || (first && !fresh)) { free(body.data); return ok; }
    note(c, (Change){ fresh ? CHANGE_ADD : CHANGE_PATCH, t, fresh ? NULL : copy_text(id), body.data });
    return true;
}

// Sends the changes from `at` on that Convex takes as one, and gives how many those were.
static uint32_t send_some(Convex *c, uint32_t at, Result *r, bool *ok) {
    const Change *one = &c->changes[at];
    const Table *t = one->table;
    Buf args = { 0 }, reply = { 0 };
    Json value;
    uint32_t n = 0;
    if (t->system && !t->files) {
        // Deleting a scheduled function means that it does not run.
        buf_say(&args, "{\"id\":");
        convex_text(&args, one->id);
        buf_say(&args, ",\"componentId\":");
        convex_text(&args, t->component);
        buf_say(&args, "}");
        buf_add(&args, "", 1);
        *ok = convex_send(c, "/api/cancel_job", args.data, false, &reply, r);
        free(args.data);
        free(reply.data);
        return 1;
    }
    const char *path = one->kind == CHANGE_ADD ? "_system/frontend/addDocument" : one->kind == CHANGE_PATCH ? "_system/frontend/patchDocumentsFields" : t->system ? "_system/frontend/fileStorageV2:deleteFiles" : "_system/frontend/deleteDocuments";
    buf_say(&args, "{\"componentId\":");
    convex_text(&args, t->component);
    if (one->kind != CHANGE_DELETE) { buf_say(&args, ",\"table\":"); convex_text(&args, t->name); }
    if (one->kind == CHANGE_PATCH) { buf_say(&args, ",\"fields\":"); buf_say(&args, one->body); }
    buf_say(&args, one->kind == CHANGE_ADD ? ",\"documents\":[" : one->kind == CHANGE_PATCH ? ",\"ids\":[" : t->system ? ",\"storageIds\":[" : ",\"toDelete\":[");
    for (; at + n < c->change_count && n < TOGETHER && args.len < HEAVY; n++) {
        const Change *next = &c->changes[at + n];
        if (next->kind != one->kind || next->table != t || (n && one->kind == CHANGE_PATCH && strcmp(next->body, one->body))) break;
        if (n) buf_say(&args, ",");
        if (one->kind == CHANGE_ADD) buf_say(&args, next->body);
        else if (one->kind == CHANGE_PATCH || t->system) convex_text(&args, next->id);
        else {
            buf_say(&args, "{\"id\":");
            convex_text(&args, next->id);
            buf_say(&args, ",\"tableName\":");
            convex_text(&args, t->name);
            buf_say(&args, "}");
        }
    }
    buf_say(&args, "]}");
    buf_add(&args, "", 1);
    *ok = convex_call(c, "mutation", path, NULL, args.data, false, &reply, &value, r);
    free(args.data);
    free(reply.data);
    return n;
}

bool convex_save(Convex *c, Result *r) {
    bool ok = true;
    c->saved = 0;
    while (ok && c->saved < c->change_count) {
        if (c->saved && service_stopped(c->session)) { ok = service_fail(r, BQL_CANCELLED, "", "Stopped."); break; }
        uint32_t n = send_some(c, c->saved, r, &ok);
        if (ok) c->saved += n;
    }
    for (uint32_t i = 0; i < c->change_count; i++) convex_table_drop(c->changes[i].table);
    if (!ok && c->saved) {
        // Convex cannot take these back, so a person has to know.
        Buf why = { 0 };
        convex_say(&why, "%s %u of %u changes were saved before that and stay.", r->error, c->saved, c->change_count);
        buf_add(&why, "", 1);
        result_fail(r, r->status, why.data);
        free(why.data);
        free(r->code);
        r->code = copy_text("partly");
    }
    convex_undo(c);
    return ok;
}

// ---- tables

static const char *over_blank(const char *p) {
    for (;;) {
        while (isspace((unsigned char)*p)) p++;
        if (p[0] == '-' && p[1] == '-') { while (*p && *p != '\n') p++; continue; }
        if (p[0] == '/' && p[1] == '*') { const char *end = strstr(p + 2, "*/"); p = end ? end + 2 : p + strlen(p); continue; }
        return p;
    }
}

static bool word(const char **p, const char *is);

bool convex_ends(const char *sql) {
    static const char *const words[] = { "begin", "commit", "end", "rollback", "savepoint", "release" };
    for (size_t i = 0; i < sizeof words / sizeof *words; i++) { const char *p = sql; if (word(&p, words[i])) return true; }
    return false;
}

static bool word(const char **p, const char *is) {
    const char *at = over_blank(*p);
    size_t n = strlen(is);
    if (sqlite3_strnicmp(at, is, (int)n) || isalnum((unsigned char)at[n]) || at[n] == '_') return false;
    *p = at + n;
    return true;
}

// SQLite has only null for a field that is not there, so `x is unset()` would be false wherever Convex is not asked it.
// It becomes `x match 0` and `x is not unset()` becomes `x match 1`, which look at the mark of the value. The length stays,
// so the place of a mistake stays too. What a field is set to is left as it is.
bool convex_lacking(const char *sql, char **out, const char **wrong) {
    enum { NONE, SAME, OTHER, IS_DISTINCT, NOT_DISTINCT, SETS } op = NONE;
    char *all = NULL;
    const char *op_at = NULL;
    uint64_t lists = 0;     // for each open bracket whether it belongs to an `in`
    int deep = 0, set = -1;
    bool in = false, when = false, first = false;
    *out = NULL;
    *wrong = "Put the field first when you ask whether it is missing, such as city is unset().";
    for (const char *p = over_blank(sql); *p; p = over_blank(p)) {
        const char *from = p;
        if (*p == '\'' || *p == '"' || *p == '`' || *p == '[') {
            char end = *p == '[' ? ']' : *p;
            for (p++; *p && (*p != end || (end != ']' && p[1] == end)); p++) if (*p == end) p++;
            if (*p) p++;
        } else if (isalpha((unsigned char)*p) || *p == '_' || (unsigned char)*p > 127) {
            while (isalnum((unsigned char)*p) || *p == '_' || *p == '$' || (unsigned char)*p > 127) p++;
            size_t n = (size_t)(p - from);
            bool was_when = when;
            in = when = false;
#define IS(text) (n == sizeof text - 1 && !sqlite3_strnicmp(from, text, (int)n))
            if (IS("is")) { op = SAME; op_at = from; continue; }
            if (IS("not") && op == SAME && (*op_at | 32) == 'i') { op = OTHER; continue; }
            if (IS("distinct") && (op == SAME || op == OTHER)) { op = op == SAME ? IS_DISTINCT : NOT_DISTINCT; continue; }
            if (IS("from") && (op == IS_DISTINCT || op == NOT_DISTINCT)) { op = op == IS_DISTINCT ? OTHER : SAME; continue; }
            if (IS("set")) { set = deep; first = true; }
            else if (set == deep && (IS("where") || IS("from") || IS("returning"))) set = -1;
            in = IS("in");
            when = IS("when");
            const char *open = over_blank(p), *shut = *open == '(' ? over_blank(open + 1) : open;
            if (IS("unset") && *open == '(' && *shut == ')') {
                p = shut + 1;
                if (op == SAME || op == OTHER) {
                    if (!all && !(all = strdup(sql))) abort();
                    memset(all + (op_at - sql), ' ', (size_t)(p - op_at));
                    memcpy(all + (op_at - sql), op == SAME ? " match 0" : " match 1", 8);
                } else if (op != SETS) {
                    const char *next = over_blank(p);
                    bool asks = *next == '=' || *next == '<' || *next == '>' || *next == '!' || (!sqlite3_strnicmp(next, "is", 2) && !isalnum((unsigned char)next[2]) && next[2] != '_');
                    if (asks || was_when || (deep && deep <= 64 && lists >> (deep - 1) & 1)) { free(all); return false; }
                }
            }
#undef IS
        } else if (*p == '=' || (*p == '<' && p[1] == '>') || (*p == '!' && p[1] == '=')) {
            bool sets = *p == '=' && set == deep && first;
            if (sets) first = false;
            op = sets ? SETS : *p == '=' ? SAME : OTHER;
            op_at = from;
            p += p[1] == '=' || p[1] == '>' ? 2 : 1;
            in = when = false;
            continue;
        } else {
            if (*p == '(') { if (deep < 64) { if (in) lists |= 1ull << deep; else lists &= ~(1ull << deep); } deep++; }
            else if (*p == ')') { if (deep) deep--; if (set > deep) set = -1; }
            else if (*p == ',' && set == deep) first = true;
            p++;
            in = when = false;
        }
        op = NONE;
    }
    *out = all;
    return true;
}

static char *name_at(const char **p) {
    const char *at = over_blank(*p);
    char end = *at == '"' || *at == '`' ? *at : *at == '[' ? ']' : 0;
    Buf out = { 0 };
    if (end) {
        for (at++; *at; at++) {
            if (*at == end) { if (at[1] != end || end == ']') { at++; break; } at++; }
            buf_add(&out, at, 1);
        }
    } else for (; isalnum((unsigned char)*at) || *at == '_' || *at == '$' || (unsigned char)*at > 127; at++) buf_add(&out, at, 1);
    buf_add(&out, "", 1);
    *p = at;
    return out.data;
}

bool convex_table_made(Convex *c, const char *sql, Result *r, bool *ok) {
    const char *p = sql;
    bool make = word(&p, "create");
    *ok = false;
    if (!make && !word(&p, "drop")) {
        if (!word(&p, "alter") && !word(&p, "vacuum") && !word(&p, "reindex")) return false;
        service_fail(r, BQL_ERROR, "", "The tables, fields and indexes of Convex are in the schema of the project. Change convex/schema.ts and deploy it.");
        return true;
    }
    if (!word(&p, "table")) {
        service_fail(r, BQL_ERROR, "", "Convex has no views or triggers, and its indexes are in convex/schema.ts. Change them there and deploy it.");
        return true;
    }
    bool quiet = false;
    if (word(&p, "if")) { quiet = true; if (make) word(&p, "not"); word(&p, "exists"); }
    char *name = name_at(&p);
    if (*over_blank(p) == '.') { p = over_blank(p) + 1; free(name); name = name_at(&p); }
    // Somebody else may have made or dropped it since, and a stop may have come before anybody knew.
    bool really = !c->reading && !c->trial && !c->together, looked = really && convex_stale(c);
    if (looked && !convex_look(c, r)) { free(name); return true; }
    Table *t = convex_table(c, name);
    // Before anybody hears that there is nothing to do, a look at how it is now.
    if ((really || c->reading) && !looked && (make == (t != NULL) || (t && t->planned))) {
        if (!convex_look(c, r)) { free(name); return true; }
        t = convex_table(c, name);
    }
    Buf args = { 0 }, reply = { 0 };
    Json value;
    char why[300];
    c->naming = true;
    // What can never work is said before anybody is asked whether it should run.
    if (c->trial) service_fail(r, BQL_ERROR, "", make ? "Convex makes a table right away, so this cannot be tried first." : "Convex drops a table right away, so this cannot be tried first.");
    else if (c->together) service_fail(r, BQL_ERROR, "", make ? "Convex makes a table right away, so this cannot be held together with other changes. Run it by itself." : "Convex drops a table right away, so this cannot be held together with other changes. Run it by itself.");
    else if ((make && t) || (!make && !t)) {
        snprintf(why, sizeof why, make ? "There is a table %.200s already." : "There is no table %.200s.", name);
        if (!(*ok = quiet)) service_fail(r, BQL_ERROR, "", why);
    } else if (t && t->system) service_fail(r, BQL_ERROR, "", "Convex keeps this table itself, so it stays.");
    else if (t && t->planned) service_fail(r, BQL_ERROR, "", "The schema of the project has this table. Take it out of convex/schema.ts and deploy that first.");
    else if (c->reading) service_fail(r, BQL_ERROR, "8", "This connection only reads right now, so nothing was changed.");
    else if (make) {
        // Everything before the last stroke names a component.
        const char *cut = strrchr(name, '/'), *component = NULL;
        for (uint32_t i = 0; cut && i < c->count; i++) if (strlen(c->tables[i]->path) == (size_t)(cut - name) && !strncmp(c->tables[i]->path, name, (size_t)(cut - name))) component = c->tables[i]->component;
        buf_say(&args, "{\"table\":");
        convex_text(&args, cut ? cut + 1 : name);
        buf_say(&args, ",\"componentId\":");
        convex_text(&args, component);
        buf_say(&args, "}");
        buf_add(&args, "", 1);
        *ok = convex_call(c, "mutation", "_system/frontend/createTable", NULL, args.data, false, &reply, &value, r);
    } else {
        buf_say(&args, "{\"tableNames\":[");
        convex_text(&args, t->name);
        buf_say(&args, "],\"componentId\":");
        convex_text(&args, t->component);
        buf_say(&args, "}");
        buf_add(&args, "", 1);
        *ok = convex_send(c, "/api/delete_tables", args.data, false, &reply, r);
        if (*ok) convex_unlearn(c, t->as);
    }
    c->naming = false;
    if (args.len) c->looked = 0;
    free(name);
    free(args.data);
    free(reply.data);
    return true;
}
