// Puts a backup back. Convex reads it first and says what would change, table by table, and nothing changes until somebody
// agrees to exactly that. Then all of it is replaced at once, or none of it.
#include "convex_import.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

// Convex takes a file in parts of at least 5 megabytes, except for the last one, and in no more than this many.
enum { PART = 8 << 20, MOST_PARTS = 10000 };

static bool plain_id(const char *id) { size_t n = strspn(id, "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_-"); return n && n < 100 && !id[n]; }

static char *id_of(Json args, const char *name, const char *why, Result *r) {
    char *id = json_string(json_get(args, name));
    if (id && plain_id(id)) return id;
    free(id);
    service_fail(r, BQL_ERROR, "", why);
    return NULL;
}

// Sends the file in parts, each read into memory by itself, so that one that got lost can go again.
static bool send_file(Convex *c, const char *id, FILE *from, uint64_t size, Result *r) {
    Web *web = &c->service.web;
    size_t part = PART;
    while (size / part >= MOST_PARTS) part *= 2;
    char *room = malloc(part), what[40], body[100];
    if (!room) abort();
    Buf reply = { 0 };
    uint64_t sent = 0;
    unsigned parts = 0;
    bool ok = true;
    c->session->seen_bytes = 0;
    while (ok && (sent < size || !parts)) {
        size_t n = fread(room, 1, part, from);
        if (!n || ferror(from)) { ok = service_fail(r, BQL_ERROR, "", "The file could not be read to its end."); break; }
        web->from = fmemopen(room, n, "rb");
        if (!web->from) abort();
        web->size = n;
        web->type = "application/octet-stream";
        snprintf(what, sizeof what, "/parts/%u", ++parts);
        ok = convex_import_ask(c, id, "PUT ", what, "", &reply, r);
        fclose(web->from);
        web->from = NULL;
        web->type = NULL;
        c->session->seen_bytes = sent += n;
    }
    snprintf(body, sizeof body, "{\"partCount\":%u,\"totalBytes\":%llu}", parts, (unsigned long long)sent);
    ok = ok && convex_import_ask(c, id, "POST ", "/complete_upload", body, &reply, r);
    free(room);
    free(reply.data);
    return ok;
}

// Asks until the import is where it has to be. `reply` holds the last answer.
static bool wait_for(Convex *c, const char *id, const char *state, Buf *reply, Result *r) {
    for (int times = 0;; times++) {
        if (!convex_import_ask(c, id, "GET ", "", NULL, reply, r)) return false;
        Json all = { reply->data, reply->data + reply->len }, now = json_get(all, "state");
        if (json_is(now, state)) return true;
        if (json_is(now, "failed")) {
            convex_import_failed(json_get(all, "error"), r);
            // A backup has many tables, so it has to be said which one does not fit any more.
            char *why = json_string(json_get(json_get(all, "error"), "message")), *table = why ? strstr(why, " in table \"") : NULL;
            if (table && r->error && r->code && !strcmp(r->code, "schema")) {
                table += strlen(" in table \"");
                table[strcspn(table, "\"")] = 0;
                Buf say = { 0 };
                convex_say(&say, "The backup does not fit the schema of \"%s\" any more, so nothing was changed. %s", table, r->error);
                buf_add(&say, "", 1);
                free(r->error);
                r->error = say.data;
            }
            free(why);
            return false;
        }
        if (json_is(now, "canceled") || json_is(now, "cancelled")) return service_fail(r, BQL_ERROR, "", "This was cancelled, so nothing was changed.");
        if (json_is(now, "completed")) return service_fail(r, BQL_ERROR, "", "This backup is back already.");
        if (c->session->cancelled) return service_fail(r, BQL_CANCELLED, "", "Stopped.");
        nanosleep(&(struct timespec){ .tv_nsec = (times < 10 ? 50 : times < 40 ? 200 : 600) * 1000000L }, NULL);
    }
}

// { id } is a backup that Convex keeps, and { from } a file on this computer that one was saved to.
static bool read_backup(Convex *c, Json args, Buf *reply, Result *r) {
    char *path = json_string(json_get(args, "from")), *id = NULL, *import = NULL;
    FILE *from = NULL;
    struct stat is = { 0 };
    bool ok = true;
    if (path) {
        free(path);
        path = convex_path(args, "from", r);
        ok = path != NULL;
        if (ok) {
            char head[4] = { 0 };
            from = fopen(path, "rbe");
            ok = from && !fstat(fileno(from), &is) && S_ISREG(is.st_mode) && fread(head, 1, 4, from) == 4 && !memcmp(head, "PK\3\4", 4) && !fseek(from, 0, SEEK_SET);
            if (!ok) service_fail(r, BQL_ERROR, "", from ? "This is no backup of Convex. Choose the zip file that one was saved to." : "This file cannot be read.");
        }
        ok = ok && convex_import_ask(c, NULL, "POST ", "", "{\"format\":\"zip\",\"mode\":\"replaceAll\"}", reply, r);
    } else if ((ok = (id = id_of(args, "id", "Say which backup, such as { id: \"…\" } or { from: \"~/Downloads/backup.zip\" }. _convex_backups has their ids.", r)) != NULL)) {
        Buf body = { 0 };
        buf_say(&body, "{\"backupId\":");
        convex_text(&body, id);
        buf_say(&body, "}");
        buf_add(&body, "", 1);
        c->service.web.method = "POST ";
        ok = convex_send(c, "/api/v1/backups/restore", body.data, false, reply, r);
        c->service.web.method = NULL;
        free(body.data);
    }
    if (ok) {
        import = json_string(json_get((Json){ reply->data, reply->data + reply->len }, "importId"));
        if (!import || !plain_id(import)) { free(import); import = NULL; ok = service_fail(r, BQL_ERROR, "", "Convex did not begin to read the backup."); }
    }
    ok = ok && (!from || send_file(c, import, from, (uint64_t)is.st_size, r)) && wait_for(c, import, "awaiting_confirmation", reply, r);
    if (ok) {
        Buf all = { 0 };
        Json tables = json_get(json_get((Json){ reply->data, reply->data + reply->len }, "plan"), "tables");
        buf_say(&all, "{\"import\":");
        convex_text(&all, import);
        buf_say(&all, ",\"tables\":");
        if (json_kind(tables) == '[') buf_add(&all, tables.p, (size_t)(tables.end - tables.p)); else buf_say(&all, "[]");
        buf_say(&all, "}");
        reply->len = 0;
        buf_add(reply, all.data, all.len);
        free(all.data);
    } else if (import) convex_import_forget(c, import);
    if (from) fclose(from);
    free(import);
    free(path);
    free(id);
    return ok;
}

// Agrees to what `read_backup` said, and waits until it is done.
static bool restore(Convex *c, Json args, Buf *reply, Result *r) {
    char *import = id_of(args, "import", "Read the backup first with _convex:read_backup, which says what would change, and give the import that it names.", r);
    if (!import) return false;
    // Whoever stops this before Convex began gets a clear answer, and so does somebody who agrees too late.
    bool ok = wait_for(c, import, "awaiting_confirmation", reply, r) && convex_import_ask(c, import, "POST ", "/confirm", "{}", reply, r);
    if (ok && !(ok = wait_for(c, import, "completed", reply, r)) && r->status == BQL_CANCELLED && convex_import_forget(c, import)) {
        // All of it was back before Convex heard that it should stop.
        result_forget(r);
        ok = true;
    }
    c->looked = 0;
    convex_touch(c);
    if (ok) {
        double written = convex_number(json_get(json_get((Json){ reply->data, reply->data + reply->len }, "result"), "documentsWritten"));
        reply->len = 0;
        convex_say(reply, "{\"documents\":%.0f.0}", written);
    }
    free(import);
    return ok;
}

static bool forget(Convex *c, Json args, Buf *reply, Result *r) {
    char *import = id_of(args, "import", "Say which one, such as { import: \"…\" }.", r);
    if (!import) return false;
    bool done = convex_import_forget(c, import);
    reply->len = 0;
    free(import);
    return !done || service_fail(r, BQL_ERROR, "", "This backup is back already.");
}

// { every: "day" or a day of the week, at: "03:30", days: 7 to 30, files: true }, all of it in UTC as Convex has it.
static bool plan(Convex *c, Json args, Buf *reply, Result *r) {
    static const char *const week[] = { "monday", "tuesday", "wednesday", "thursday", "friday", "saturday", "sunday" };
    char *every = json_string(json_get(args, "every")), *at = json_string(json_get(args, "at"));
    Json days = json_get(args, "days");
    double keep = days.p ? convex_number(days) : 7;
    int hour = -1, minute = -1, read = 0, day = -1;
    for (int i = 0; every && i < 7; i++) if (!strcasecmp(every, week[i])) day = i;
    bool ok = every && (day >= 0 || !strcasecmp(every, "day"));
    if (!ok) service_fail(r, BQL_ERROR, "", "Convex makes backups every day or on one day of the week, such as { every: \"monday\", at: \"03:30\" }.");
    else if (!(ok = at && sscanf(at, "%2d:%2d%n", &hour, &minute, &read) == 2 && !at[read] && hour >= 0 && hour < 24 && minute >= 0 && minute < 60)) service_fail(r, BQL_ERROR, "", "Say at what time in UTC, such as { every: \"day\", at: \"03:30\" }.");
    else if (!(ok = keep >= 7 && keep <= 30 && keep == (int)keep)) service_fail(r, BQL_ERROR, "", "Convex keeps such a backup for 7 to 30 days.");
    if (ok) {
        Buf body = { 0 };
        if (day < 0) buf_say(&body, "{\"frequency\":\"daily\""); else convex_say(&body, "{\"frequency\":\"weekly\",\"dayOfWeek\":\"%s\"", week[day]);
        convex_say(&body, ",\"hourUtc\":%d,\"minuteUtc\":%d,\"expirationDeltaSecs\":%d,\"includeStorage\":%s}", hour, minute, (int)keep * 86400, json_kind(json_get(args, "files")) == 'f' ? "false" : "true");
        buf_add(&body, "", 1);
        c->service.web.method = "PUT ";
        ok = convex_send(c, "/api/v1/backups/schedule", body.data, false, reply, r);
        c->service.web.method = NULL;
        if (!ok && r->error && strstr(r->error, "are only available on")) service_fail(r, BQL_ERROR, "plan", "Backups on a schedule need the Pro plan of Convex.");
        free(body.data);
        reply->len = 0;
    }
    free(every);
    free(at);
    return ok;
}

static bool unplan(Convex *c, Json args, Buf *reply, Result *r) {
    c->service.web.method = "DELETE ";
    bool ok = convex_send(c, "/api/v1/backups/schedule", NULL, false, reply, r);
    c->service.web.method = NULL;
    reply->len = 0;
    return ok;
}

bool convex_restore_command(Convex *c, const char *name, Json args, Buf *reply, Result *r, bool *ok) {
    static const struct { const char *name; bool (*does)(Convex *, Json, Buf *, Result *); bool person; } all[] = {
        { "read_backup", read_backup, true }, { "restore_backup", restore, true }, { "forget_restore", forget, true }, { "schedule_backups", plan, false }, { "unschedule_backups", unplan, false },
    };
    for (size_t i = 0; i < sizeof all / sizeof *all; i++) {
        if (strcmp(name, all[i].name)) continue;
        *ok = all[i].person && c->session->agent ? service_fail(r, BQL_ERROR, "", "A backup replaces every table, so only the person can put one back, in BloodQL.") : all[i].does(c, args, reply, r);
        return true;
    }
    return false;
}
