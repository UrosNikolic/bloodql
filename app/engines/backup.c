// Runs pg_dump, pg_restore and mysqldump with the connection a session already has. Nothing secret stands in a
// command line, where every program on the computer could read it.
#include "duck.h"
#include "backup.h"
#include "bak.h"
#include "cross.h"
#include "far.h"
#include "pack.h"
#include "process.h"
#include "script.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

extern char **environ;

// The next `c`, or the end of the text. The one of the system is missing on older Macs.
static const char *until(const char *p, char c) { while (*p && *p != c) p++; return p; }

static void text(Result *r, const char *t) { result_value(r, t ? t : "", t ? strlen(t) : 0, !t); }

// ---- which program

typedef struct { char *path; int major, minor; bool maria; } Tool;

// Where package managers and installers put them. An app that is started from the desktop has only a short PATH.
static const char *const PLACES[] = {
    "/usr/lib/postgresql/*/bin", "/usr/pgsql-*/bin", "/usr/lib/postgresql*/bin",
    "/opt/homebrew/bin", "/opt/homebrew/opt/libpq/bin", "/opt/homebrew/opt/postgresql@*/bin",
    "/opt/homebrew/opt/mysql*/bin", "/opt/homebrew/opt/mariadb*/bin",
    "/usr/local/bin", "/usr/local/opt/libpq/bin", "/usr/local/opt/postgresql@*/bin", "/usr/local/opt/mysql*/bin",
    "/usr/local/mysql/bin", "/usr/local/mysql-*/bin", "/usr/local/pgsql/bin",
    "/Applications/Postgres.app/Contents/Versions/*/bin", "/Library/PostgreSQL/*/bin",
    NULL
};

// The first number with a point after "Ver" or the name, as in `pg_dump (PostgreSQL) 18.7` and `mysqldump  Ver 9.4.0 for Linux`.
static void version_of(Tool *t, const char *said) {
    const char *p = said ? strstr(said, "Distrib ") : NULL;
    if (!p && said) p = strstr(said, "from ");
    for (p = p ? p : said; p && *p; p++) {
        if (!isdigit((unsigned char)*p) || (p > said && (isalnum((unsigned char)p[-1]) || p[-1] == '.'))) continue;
        t->major = atoi(p);
        while (isdigit((unsigned char)*p)) p++;
        t->minor = *p == '.' ? atoi(p + 1) : 0;
        return;
    }
}

static void consider(Tool **all, uint32_t *n, const char *folder, size_t len, const char *name) {
    char path[1024];
    if ((size_t)snprintf(path, sizeof path, "%.*s/%s", (int)len, folder, name) >= sizeof path || access(path, X_OK) != 0) return;
    char *real = realpath(path, NULL);
    if (!real) return;
    for (uint32_t i = 0; i < *n; i++) if (!strcmp((*all)[i].path, real)) { free(real); return; }
    Tool t = { .path = real };
    const char *ask[] = { real, "--version", NULL };
    char *said = NULL;
    if (run_program(ask, NULL, &said) == 0) version_of(&t, said);
    t.maria = said && strstr(said, "MariaDB");
    free(said);
    if (!t.major) { free(real); return; }
    *all = realloc(*all, (*n + 1) * sizeof **all);
    if (!*all) abort();
    (*all)[(*n)++] = t;
}

static void look_for(Tool **all, uint32_t *n, const char *folder, const char *name) {
    // A folder that somebody chose goes before everything.
    if (folder && *folder) { consider(all, n, folder, strlen(folder), name); if (*n) return; }
    const char *path = getenv("PATH");
    for (const char *p = path; p && *p;) {
        const char *end = until(p, ':');
        if (end > p) consider(all, n, p, (size_t)(end - p), name);
        p = *end ? end + 1 : end;
    }
    for (int i = 0; PLACES[i]; i++) {
        glob_t g;
        if (glob(PLACES[i], 0, NULL, &g) == 0) for (size_t k = 0; k < g.gl_pathc; k++) consider(all, n, g.gl_pathv[k], strlen(g.gl_pathv[k]), name);
        globfree(&g);
    }
}

static void drop_tools(Tool *all, uint32_t n) { for (uint32_t i = 0; i < n; i++) free(all[i].path); free(all); }

// The one that is as old as the server, or the next newer one. An older one is not used, as it does not know
// everything the server has. Without any that fits, `best` is the newest there is.
static bool pick(const Tool *all, uint32_t n, const Reach *to, Tool *best) {
    bool fits = false;
    *best = (Tool){ 0 };
    for (uint32_t i = 0; i < n; i++) {
        int64_t v = (int64_t)all[i].major * 1000 + all[i].minor, want = (int64_t)to->major * 1000 + to->minor, had = (int64_t)best->major * 1000 + best->minor;
        bool good = v >= want;
        if (!best->path || (good && !fits) || (good == fits && (good ? v < had : v > had))) { *best = all[i]; fits = good; }
    }
    return fits;
}

// MySQL and MariaDB can each have a program called mysqldump. The one of MySQL leaves out what only MariaDB has, so
// there it does not count. The one of MariaDB saves MySQL too, and is used when nothing else fits.
static bool choose(Tool **all, uint32_t *n, const Reach *to, const char *folder, const char *name, const char *other, Tool *best) {
    look_for(all, n, folder, name);
    if (*other && (to->maria || !*n)) look_for(all, n, folder, other);
    uint32_t own = 0;
    for (uint32_t i = 0; i < *n; i++) if ((*all)[i].maria == to->maria) { Tool t = (*all)[i]; (*all)[i] = (*all)[own]; (*all)[own++] = t; }
    if (pick(*all, own, to, best)) return true;
    if (to->maria || own == *n) return false;
    Tool had = *best;
    if (pick(*all + own, *n - own, to, best)) return true;
    if (had.path) *best = had;
    return false;
}

// ---- running it

static void result_drop_error(Result *r) { free(r->error); r->error = NULL; r->status = BQL_OK; }

static bool stopped(Session *s) {
    pthread_mutex_lock(&s->lock);
    bool yes = s->cancelled || s->closing;
    pthread_mutex_unlock(&s->lock);
    return yes;
}

typedef struct {
    Session *s;
    // Lines of the program that say a table is done, and lines that say what went wrong.
    const char *step;
    Buf wrong;
    uint32_t faults;
    char line[2048];
    size_t len;
    const char *path;
} Watch;

static bool starts(const char *p, const char *with) { return !strncmp(p, with, strlen(with)); }

static void one_line(Watch *w) {
    w->line[w->len] = 0;
    w->len = 0;
    char *p = w->line;
    if (w->step && strstr(p, w->step)) { w->s->seen_rows++; return; }
    char *says = strstr(p, "error: ");
    bool more = false;
    if (says) says += 7;
    else if ((says = strstr(p, "detail: "))) { says += 8; more = true; }
    else if ((says = strstr(p, "hint: "))) { says += 6; more = true; }
    else if ((says = strstr(p, "Got error: "))) says += 11;
    else if (starts(p, "mysqldump: ") && !strstr(p, "Warning")) says = p + 11;
    else if (starts(p, "mariadb-dump: ") && !strstr(p, "Warning")) says = p + 14;
    else if (starts(p, "DETAIL:  ")) { says = p + 9; more = true; }
    else return;
    if (starts(says, "ERROR:  ")) says += 8;
    if (w->wrong.len > 20000) return;
    if (w->wrong.len) buf_add(&w->wrong, more ? " " : "\n", 1);
    buf_add(&w->wrong, says, strlen(says));
}

static void watch_all(Watch *w, Program *p) {
    char part[4096];
    for (;;) {
        struct pollfd on = { .fd = p->errors, .events = POLLIN };
        int ready = poll(&on, 1, 100);
        struct stat st;
        if (w->path && stat(w->path, &st) == 0) w->s->seen_bytes = (uint64_t)st.st_size;
        if (stopped(w->s)) return;
        if (ready <= 0) continue;
        ssize_t n = read(p->errors, part, sizeof part);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        for (ssize_t i = 0; i < n; i++) {
            if (part[i] == '\n') one_line(w);
            else if (w->len + 1 < sizeof w->line) w->line[w->len++] = part[i];
        }
    }
    if (w->len) one_line(w);
    if (w->wrong.len) buf_add(&w->wrong, "", 1);
}

// What is in `own` takes the place of what this app has. Everything is in English, as its lines are read.
static char **environment(const Buf *own) {
    size_t n = 0, m = 0;
    while (environ[n]) n++;
    for (const char *p = own->data; p && *p; p += strlen(p) + 1) m++;
    char **out = calloc(n + m + 4, sizeof *out);
    if (!out) abort();
    size_t k = 0;
    static char english[] = "LC_ALL=C";
    out[k++] = english;
    for (char *p = own->data; p && *p; p += strlen(p) + 1) out[k++] = p;
    size_t mine = k;
    for (size_t i = 0; i < n; i++) {
        const char *eq = strchr(environ[i], '=');
        size_t len = eq ? (size_t)(eq - environ[i]) + 1 : strlen(environ[i]);
        bool known = false;
        for (size_t j = 0; j < mine && !known; j++) known = !strncmp(out[j], environ[i], len);
        // Settings of a shell must not send a backup of one server to another.
        if (!known && !(own->len && starts(environ[i], "PGSERVICE="))) out[k++] = environ[i];
    }
    return out;
}

static bool ran(Session *s, Result *r, const Tool *tool, const char *const *args, const Reach *to, const char *step, const char *path) {
    char **env = environment(&to->env);
    Watch w = { .s = s, .step = step, .path = path };
    s->seen_rows = s->seen_bytes = 0;
    Program p = start_tool(args, env, to->options.len ? to->options.data : NULL, -1);
    free(env);
    char why[1200] = "";
    if (p.pid <= 0) snprintf(why, sizeof why, "%s could not be started.", tool->path);
    else {
        watch_all(&w, &p);
        if (stopped(s)) result_fail(r, BQL_CANCELLED, "Stopped.");
        else {
            int code = program_code(&p);
            if (code) snprintf(why, sizeof why, "%s", w.wrong.len ? w.wrong.data : code < 0 ? "It ended before it was finished." : "It ended without saying why.");
        }
    }
    if (*why) result_fail(r, BQL_ERROR, why);
    end_program(&p);
    free(w.wrong.data);
    return r->status == BQL_OK;
}

// Turns an archive into SQL, piece by piece as it is read. What it says goes with the end of the pipe.
typedef struct { Program p; Watch w; char path[40]; pthread_t thread; bool on; } Unpack;

static void *unpack_main(void *arg) {
    Unpack *u = arg;
    char part[4096];
    for (ssize_t n; (n = read(u->p.errors, part, sizeof part)) > 0 || (n < 0 && errno == EINTR);) for (ssize_t i = 0; i < n; i++) {
        if (part[i] == '\n') one_line(&u->w);
        else if (u->w.len + 1 < sizeof u->w.line) u->w.line[u->w.len++] = part[i];
    }
    if (u->w.len) one_line(&u->w);
    buf_add(&u->w.wrong, "", 1);
    cross_wrote(u->path, program_code(&u->p) == 0 ? NULL : *u->w.wrong.data ? u->w.wrong.data : "The backup could not be read to its end.");
    return NULL;
}

static bool unpack(Session *s, Unpack *u, const char *const *args) {
    uint64_t id = bql_cross(0, NULL, 0);
    if (!id) return false;
    *u = (Unpack){ .w = { .s = s } };
    snprintf(u->path, sizeof u->path, "cross:%llu", (unsigned long long)id);
    u->p = start_tool(args, environ, NULL, cross_write(u->path));
    u->on = u->p.pid > 0 && pthread_create(&u->thread, NULL, unpack_main, u) == 0;
    if (!u->on) { bql_cross_drop(id); end_program(&u->p); }
    return u->on;
}

static void unpack_end(Unpack *u) {
    if (!u->on) return;
    // Nobody reads any more, so a program that still writes finds a closed pipe and ends.
    cross_done(u->path);
    pthread_join(u->thread, NULL);
    end_program(&u->p);
    free(u->w.wrong.data);
}

// ---- SQLite

static bool lite_fail(Result *r, sqlite3 *db, sqlite3 *other) {
    result_fail(r, BQL_ERROR, sqlite3_errmsg(db));
    sqlite3_close(other);
    return false;
}

// Every page goes from one file into the other. Somebody who writes meanwhile only makes it start again.
static bool pages(Session *s, Result *r, sqlite3 *from, sqlite3 *to, sqlite3 *other) {
    sqlite3_backup *b = sqlite3_backup_init(to, "main", from, "main");
    if (!b) return lite_fail(r, to, other);
    int rc, busy = 0;
    int64_t size = 4096;
    sqlite3_stmt *q = NULL;
    if (sqlite3_prepare_v2(from, "pragma page_size", -1, &q, NULL) == SQLITE_OK && sqlite3_step(q) == SQLITE_ROW) size = sqlite3_column_int64(q, 0);
    sqlite3_finalize(q);
    do {
        rc = sqlite3_backup_step(b, 2048);
        int64_t all = sqlite3_backup_pagecount(b), left = sqlite3_backup_remaining(b);
        // Thousandths, as nobody knows a page.
        s->seen_rows = all ? (uint64_t)((all - left) * 1000 / all) : 0;
        s->seen_bytes = (uint64_t)((all - left) * size);
        if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED) { if (++busy > 200) break; sqlite3_sleep(50); } else busy = 0;
    } while (!stopped(s) && (rc == SQLITE_OK || rc == SQLITE_BUSY || rc == SQLITE_LOCKED));
    bool halted = rc != SQLITE_DONE && stopped(s);
    int end = sqlite3_backup_finish(b);
    if (rc == SQLITE_DONE && end == SQLITE_OK) return true;
    if (halted) { result_fail(r, BQL_CANCELLED, "Stopped."); sqlite3_close(other); return false; }
    if (rc == SQLITE_BUSY || rc == SQLITE_LOCKED) { result_fail(r, BQL_ERROR, "Another program keeps this database locked."); sqlite3_close(other); return false; }
    return lite_fail(r, to, other);
}

static bool lite_save(Session *s, Result *r, const char *part) {
    Lite *db = s->conn;
    if (db->there) {
        int fd = open(part, O_CREAT | O_WRONLY | O_TRUNC | O_CLOEXEC, 0600);
        if (fd < 0) { result_fail(r, BQL_ERROR, "The backup could not be written there."); return false; }
        bool ok = lite_fetch(s, db, fd, r);
        if (close(fd) != 0 && ok) { result_fail(r, BQL_ERROR, strerror(errno)); ok = false; }
        return ok;
    }
    sqlite3 *to = NULL;
    if (sqlite3_open_v2(part, &to, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOMUTEX, NULL) != SQLITE_OK) return lite_fail(r, to, to);
    if (!pages(s, r, db->here, to, to)) return false;
    // A backup is one file, without the one for writing ahead beside it.
    sqlite3_exec(to, "pragma journal_mode = delete", NULL, NULL, NULL);
    return sqlite3_close(to) == SQLITE_OK || lite_fail(r, to, to);
}

static bool lite_back(Session *s, Result *r, const char *path) {
    Lite *db = s->conn;
    if (db->there) {
        int fd = open(path, O_RDONLY | O_CLOEXEC);
        if (fd < 0) { result_fail(r, BQL_ERROR, "The file could not be read."); return false; }
        bool ok = lite_send(s, db, fd, r);
        close(fd);
        return ok;
    }
    sqlite3 *from = NULL;
    if (sqlite3_open_v2(path, &from, SQLITE_OPEN_READONLY | SQLITE_OPEN_NOMUTEX, NULL) != SQLITE_OK) return lite_fail(r, from, from);
    sqlite3_stmt *q = NULL;
    bool whole = sqlite3_prepare_v2(from, "pragma quick_check(1)", -1, &q, NULL) == SQLITE_OK && sqlite3_step(q) == SQLITE_ROW && !strcmp((const char *)sqlite3_column_text(q, 0), "ok");
    sqlite3_finalize(q);
    if (!whole) { result_fail(r, BQL_ERROR, "This file is damaged or is no SQLite database, so nothing was changed."); sqlite3_close(from); return false; }
    if (!pages(s, r, from, db->here, from)) return false;
    sqlite3_close(from);
    return true;
}

// ---- what a request can ask for

static const char *value(const Statement *st, uint32_t i) { return i < st->params && st->values[i] ? st->values[i] : ""; }

// Which program there is for a server, for the window to show before anything starts.
static void find(Reach *to, const Statement *st, Result *r) {
    Tool *all = NULL, best;
    uint32_t n = 0;
    bool fits = choose(&all, &n, to, value(st, 0), value(st, 1), value(st, 2), &best);
    result_columns(r, 5);
    if (r->names) for (int i = 0; i < 5; i++) { free(r->names[i]); r->names[i] = copy_text((const char *[]){ "program", "version", "server", "fits", "maria" }[i]); }
    char v[32];
    snprintf(v, sizeof v, "%d.%d", best.major, best.minor);
    text(r, best.path);
    text(r, best.path ? v : NULL);
    text(r, to->named);
    text(r, fits ? "yes" : "no");
    text(r, to->maria ? "yes" : "no");
    drop_tools(all, n);
}

// `save`, the file, the folder of the programs, their name and another one, the words that count a table, and then what
// the program is told. A percent sign stands for the unfinished file.
static void save(Session *s, Reach *to, const Statement *st, Result *r) {
    const char *path = value(st, 0);
    char *part = malloc(strlen(path) + 6);
    if (!part) abort();
    sprintf(part, "%s.part", path);
    if (access(path, F_OK) == 0) { result_fail(r, BQL_ERROR, "There is a file with this name already. Choose another one."); free(part); return; }
    unlink(part);
    bool good = false;
    if (s->engine == &sqlite_engine) good = lite_save(s, r, part);
    else if (s->engine == &duck_engine) good = duck_save(s->conn, part, r);
    else {
        // Nobody else may read what was in the database.
        int fd = open(part, O_CREAT | O_WRONLY | O_EXCL | O_CLOEXEC, 0600);
        Tool *all = NULL, best;
        uint32_t n = 0;
        bool fits = choose(&all, &n, to, value(st, 1), value(st, 2), value(st, 3), &best);
        if (fd < 0) {
            char why[1200];
            snprintf(why, sizeof why, "%s could not be written. %s.", path, strerror(errno));
            result_fail(r, BQL_ERROR, why);
        } else if (!fits) {
            char why[1200];
            if (best.path) snprintf(why, sizeof why, "%s is version %d.%d, and the server is %s. A backup needs one that is as new as the server.", best.path, best.major, best.minor, to->named);
            else snprintf(why, sizeof why, "There is no %s on this computer.", value(st, to->maria ? 3 : 2));
            result_fail(r, BQL_ERROR, why);
        } else {
            const char **args = calloc(st->params + 3u, sizeof *args);
            if (!args) abort();
            char *spot = malloc(strlen(part) + 64);
            if (!spot) abort();
            uint32_t k = 0;
            args[k++] = best.path;
            // It has to come first, and a pipe is a file nobody else can open.
            if (to->options.len && s->engine == &mysql_engine) args[k++] = "--defaults-extra-file=/dev/fd/3";
            for (uint32_t i = 5; i < st->params; i++) {
                const char *a = value(st, i), *sign = strchr(a, '%');
                if (*a == '-' && sign && !sign[1] && strlen(a) < 60) { sprintf(spot, "%.*s%s", (int)(sign - a), a, part); a = spot; }
                args[k++] = a;
            }
            good = ran(s, r, &best, args, to, value(st, 4), part);
            if (!good && r->error && strstr(r->error, "does not support compression")) {
                // Built without the fast kind. The usual one is always there.
                uint32_t to_k = 0;
                for (uint32_t i = 0; i < k; i++) if (!starts(args[i], "--compress=")) args[to_k++] = args[i];
                args[to_k] = NULL;
                result_drop_error(r);
                good = ran(s, r, &best, args, to, value(st, 4), part);
            }
            free(spot);
            free(args);
        }
        if (fd >= 0) close(fd);
        drop_tools(all, n);
    }
    struct stat made;
    if (good && stat(part, &made) == 0) {
        int fd = open(part, O_RDONLY | O_CLOEXEC);
        if (fd >= 0) { fsync(fd); close(fd); }
        chmod(part, 0600);
        if (rename(part, path) == 0) { r->written = (uint64_t)made.st_size; r->affected = s->seen_rows; }
        else { result_fail(r, BQL_ERROR, strerror(errno)); good = false; }
    }
    if (!good) unlink(part);
    free(part);
}

// Runs one statement on the connection of this session.
static bool tell_server(Session *s, const char *sql, Result *r) {
    Request q = { .statements = 1, .list = &(Statement){ .sql = sql, .expected = -1 } };
    s->engine->run(s, &q, r);
    return r->status == BQL_OK;
}

static void quoted(Buf *b, const char *name, char with) {
    buf_add(b, &with, 1);
    for (const char *p = name; *p; p++) {
        if (with == '\'' ? *p == '\'' || *p == '\\' : *p == with) buf_add(b, with == '\'' ? "\\" : &with, 1);
        buf_add(b, p, 1);
    }
    buf_add(b, &with, 1);
}

// The same session in another database from now on.
static bool go_to(Session *s, const char *target, Result *r) {
    if (s->conn) s->engine->close(s);
    char *new = copy_text(target);
    free(s->target);
    s->target = new;
    return s->engine->open(s, r);
}

static bool make_file(const char *path, Result *r) {
    int fd = open(path, O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0600);
    if (fd < 0) {
        char why[1200];
        snprintf(why, sizeof why, errno == EEXIST ? "There is a file called %s already." : "%s could not be written.", path);
        result_fail(r, BQL_ERROR, why);
        return false;
    }
    close(fd);
    return true;
}

// `restore`, the file, the folder of the programs, the database it goes into, `new` when that one is made first, `yes`
// when owners and rights are left out, and then what pg_restore is told when the file is an archive. The second
// statement says how the SQL in the file, or the one that pg_restore makes of it, is run.
static void restore(Session *s, Reach *to, Request *q, Result *r) {
    const Statement *st = &q->list[0];
    const char *database = value(st, 2);
    bool duck = s->engine == &duck_engine, lite = duck || s->engine == &sqlite_engine, pg = s->engine == &pg_engine, new = !strcmp(value(st, 3), "new"), archive = st->params > 5, sql = q->statements > 1;
    if (!lite && !sql) { result_fail(r, BQL_ERROR, "There is nothing to run."); return; }
    Tool *all = NULL, best = { 0 };
    uint32_t n = 0;
    if (archive) {
        look_for(&all, &n, value(st, 1), "pg_restore");
        pick(all, n, to, &best);
        if (!best.path) { result_fail(r, BQL_ERROR, "This backup needs pg_restore, which is not on this computer."); return; }
    }
    char *home = copy_text(s->target);
    Buf words = { 0 };
    bool made = false;
    if (new && *database) {
        if (lite) made = *s->ssh ? lite_make(s, database, r) : make_file(database, r);
        else {
            buf_say(&words, "create database ");
            quoted(&words, database, pg ? '"' : '`');
            if (pg) buf_say(&words, " template template0");
            buf_add(&words, "", 1);
            made = tell_server(s, words.data, r);
        }
    }
    bool good = made || !new || !*database;
    // Rows and names of an answer to our own statement are nobody's business.
    if (good) result_columns(r, 0);
    if (good && *database) {
        words.len = 0;
        if (lite) buf_say(&words, database); else { buf_say(&words, home); buf_say(&words, " dbname="); quoted(&words, database, '\''); }
        buf_add(&words, "", 1);
        good = go_to(s, words.data, r);
    }
    if (good && sql) {
        Unpack u = { 0 };
        Statement script = q->list[1];
        Request run = { .ticket = q->ticket, .statements = 1, .list = &script, .load = true, .backup = true, .bare = !strcmp(value(st, 4), "yes") };
        s->seen_rows = s->seen_bytes = 0;
        if (archive) {
            const char **args = calloc(st->params, sizeof *args);
            if (!args) abort();
            uint32_t k = 0;
            args[k++] = best.path;
            for (uint32_t i = 5; i < st->params; i++) args[k++] = value(st, i);
            args[k++] = value(st, 0);
            if (!unpack(s, &u, args)) result_fail(r, BQL_ERROR, "pg_restore could not be started.");
            free(args);
            script.sql = u.path;
        }
        if (r->status == BQL_OK) script_run(s, &run, r);
        r->affected = s->seen_rows;
        unpack_end(&u);
        good = r->status == BQL_OK;
    } else if (good) {
        // What was there before stays beside it, as this is the one restore that cannot be taken back.
        char *kept = NULL;
        bool far = *s->ssh != 0;
        if (duck && new) {
            // What was made above only kept the name free.
            Duck *d = s->conn;
            char *none = duck_replace(d, value(st, 0), r);
            good = none != NULL;
            if (none) unlink(none);
            free(none);
        } else if (duck) {
            kept = duck_replace(s->conn, value(st, 0), r);
            good = kept != NULL;
        } else if (!new && far) {
            kept = lite_keep(s, s->conn, s->target, r);
            good = kept != NULL;
        } else if (!new) {
            kept = malloc(strlen(s->target) + 32);
            if (!kept) abort();
            sprintf(kept, "%s.before", s->target);
            for (int i = 2; access(kept, F_OK) == 0 && i < 1000; i++) sprintf(kept, "%s.before%d", s->target, i);
            good = lite_save(s, r, kept);
        }
        good = good && (duck || lite_back(s, r, value(st, 0)));
        if (kept && !good && !duck) { if (far) lite_unmake(s, kept); else unlink(kept); }
        if (kept && good) { free(r->command); r->command = kept; } else free(kept);
    }
    if (!good && made) {
        // Half a database helps nobody, and this one is not older than a moment.
        Result *none = result_new();
        pthread_mutex_lock(&s->lock);
        bool was = s->cancelled;
        s->cancelled = false;
        pthread_mutex_unlock(&s->lock);
        if (lite) {
            if (s->conn) s->engine->close(s);
            if (*s->ssh) lite_unmake(s, database); else unlink(database);
        } else if (go_to(s, home, none)) {
            words.len = 0;
            buf_say(&words, "drop database ");
            quoted(&words, database, pg ? '"' : '`');
            if (pg && to->major >= 13) buf_say(&words, " with (force)");
            buf_add(&words, "", 1);
            tell_server(s, words.data, none);
        }
        result_drop(none);
        pthread_mutex_lock(&s->lock);
        s->cancelled = was;
        pthread_mutex_unlock(&s->lock);
    }
    // The next request finds the session where it was.
    if (strcmp(s->target, home) != 0) {
        if (s->conn) s->engine->close(s);
        free(s->target);
        s->target = home;
    } else free(home);
    free(words.data);
    drop_tools(all, n);
}

// ---- ClickHouse, which makes its backups itself, on its own disk or in a bucket

// One value of the first row, for as long as that answer is not looked at again.
static const char *cell_of(Result *r, uint32_t column) {
    static _Thread_local char out[4][1200];
    const char *p = r->text.data;
    if (!r->rows || column >= r->columns) return "";
    for (uint32_t i = 0;; i++) {
        uint64_t n = 0;
        for (int by = 0;; by += 7) { uint8_t b = (uint8_t)*p++; n |= (uint64_t)(b & 127) << by; if (b < 128) break; }
        // Zero stands for null, and every length is one more.
        if (n) n--;
        if (i == column) { snprintf(out[column % 4], sizeof out[0], "%.*s", n < 1100 ? (int)n : 1100, p); return out[column % 4]; }
        p += n;
    }
}

// The statement starts it, and the server says how far it is until it is over.
static void house_work(Session *s, const Statement *st, Result *r) {
    uint8_t seed[8];
    FILE *f = fopen("/dev/urandom", "r");
    if (!f || fread(seed, 1, sizeof seed, f) != sizeof seed) { if (f) fclose(f); result_fail(r, BQL_ERROR, "This could not be started."); return; }
    fclose(f);
    char id[40], ask[400];
    snprintf(id, sizeof id, "bloodql-%02x%02x%02x%02x%02x%02x%02x%02x", seed[0], seed[1], seed[2], seed[3], seed[4], seed[5], seed[6], seed[7]);
    Buf go = { 0 };
    buf_say(&go, st->sql);
    buf_say(&go, ", id='");
    buf_say(&go, id);
    buf_say(&go, "' async");
    buf_add(&go, "", 1);
    bool began = tell_server(s, go.data, r);
    free(go.data);
    if (!began) return;
    result_columns(r, 0);
    s->seen_rows = s->seen_bytes = 0;
    bool told = false;
    uint32_t lost = 0;
    snprintf(ask, sizeof ask, "select toString(status), error, toString(greatest(num_files, files_read)), toString(greatest(total_size, bytes_read, compressed_size)) from system.backups where id = '%s'", id);
    for (;;) {
        Result *is = result_new();
        bool ok = tell_server(s, ask, is);
        if (stopped(s) && !told) {
            // The answer to this very question may have been stopped too, so what counts is what the server says next.
            told = true;
            pthread_mutex_lock(&s->lock);
            bool closing = s->closing;
            s->cancelled = false;
            pthread_mutex_unlock(&s->lock);
            char kill[300];
            snprintf(kill, sizeof kill, "kill query where query_id in (select query_id from system.backups where id = '%s') async", id);
            Result *none = result_new();
            tell_server(s, kill, none);
            result_drop(none);
            result_drop(is);
            if (closing) { result_fail(r, BQL_CANCELLED, "Stopped."); return; }
            continue;
        }
        const char *state = ok ? cell_of(is, 0) : "";
        if (!ok || !*state) {
            // A server that is busy may miss one question. One that is gone stays silent.
            if (++lost > 20) { result_fail(r, BQL_LOST, ok ? "The server does not know this backup any more." : is->error); result_drop(is); return; }
        } else {
            lost = 0;
            s->seen_rows = strtoull(cell_of(is, 2), NULL, 10);
            s->seen_bytes = strtoull(cell_of(is, 3), NULL, 10);
            if (strstr(state, "CANCELLED")) result_fail(r, BQL_CANCELLED, "Stopped.");
            else if (strstr(state, "FAILED")) {
                // It comes with the inside of the server, which helps nobody here.
                char *why = (char *)cell_of(is, 1), *end = strstr(why, ", Stack trace"), *from = strstr(why, "DB::Exception: ");
                if (end) *end = 0;
                result_fail(r, told ? BQL_CANCELLED : BQL_ERROR, from ? from + 15 : why);
            }
            if (r->status != BQL_OK || !strcmp(state, "BACKUP_CREATED") || !strcmp(state, "RESTORED")) {
                r->written = s->seen_bytes;
                r->affected = 0;
                result_drop(is);
                return;
            }
        }
        result_drop(is);
        usleep(200000);
    }
}

// ---- what is in a file

typedef struct { FILE *f; uint8_t in[65536]; Buf head; } Start;

static size_t start_more(void *arg, const uint8_t **data) { Start *t = arg; *data = t->in; return fread(t->in, 1, sizeof t->in, t->f); }
static bool start_take(void *arg, const uint8_t *data, size_t n) { Start *t = arg; buf_add(&t->head, data, n); return t->head.len < 1 << 20; }

// The rest of the line behind `words`, up to `stop`.
static char *behind(const char *head, const char *words, const char *stop) {
    const char *p = head ? strstr(head, words) : NULL;
    if (!p) return copy_text("");
    p += strlen(words);
    while (*p == ' ') p++;
    size_t n = strcspn(p, stop);
    while (n && p[n - 1] == ' ') n--;
    char *out = malloc(n + 1);
    if (!out) abort();
    memcpy(out, p, n);
    out[n] = 0;
    return out;
}

// `look`, the file and the folder of the programs. Says what kind of backup it is, the database it was made from, its
// version, how many tables have rows in it, when it was made, whether its end is missing, the database it
// chooses itself, and whose names in it this server does not know.
static void look(Session *s, Reach *to, const Statement *st, Result *r) {
    const char *path = value(st, 0);
    result_columns(r, 8);
    static const char *const names[] = { "kind", "database", "version", "tables", "made", "ends", "chooses", "strangers" };
    for (int i = 0; i < 8; i++) { r->names[i] = copy_text(names[i]); r->types[i] = copy_text("text"); }
    if (bql_duck_is((const uint8_t *)path, strlen(path))) {
        text(r, "duckdb");
        for (int i = 1; i < 8; i++) text(r, "");
        r->rows = 1;
        return;
    }
    struct stat is;
    char inside[1200];
    snprintf(inside, sizeof inside, "%s/toc.dat", path);
    bool folder = stat(path, &is) == 0 && S_ISDIR(is.st_mode) && access(inside, R_OK) == 0;
    Start t = { .f = folder ? NULL : fopen(path, "rb") };
    if (!folder && !t.f) { result_fail(r, BQL_ERROR, "The file could not be read."); return; }
    size_t n = t.f ? fread(t.in, 1, 512, t.f) : 0;
    bool tar = n > 262 && !memcmp(t.in + 257, "ustar", 5);
    bool archive = folder || (n > 5 && !memcmp(t.in, "PGDMP", 5)) || tar;
    if (n >= 16 && !memcmp(t.in, "SQLite format 3", 16)) {
        fclose(t.f);
        text(r, "sqlite");
        for (int i = 1; i < 8; i++) text(r, "");
        r->rows = 1;
        return;
    }
    if (archive) {
        if (t.f) fclose(t.f);
        Tool *all = NULL, best;
        uint32_t k = 0;
        look_for(&all, &k, value(st, 1), "pg_restore");
        pick(all, k, to, &best);
        char *list = NULL;
        const char *ask[] = { best.path, "--list", path, NULL };
        if (!best.path) result_fail(r, BQL_ERROR, "This backup needs pg_restore, which is not on this computer.");
        else if (run_program(ask, NULL, &list) != 0 || !list) result_fail(r, BQL_ERROR, "This backup cannot be read. It may be damaged, or made by a newer pg_dump than the one here.");
        else {
            char *database = behind(list, "dbname:", "\n"), *version = behind(list, "Dumped from database version:", " \n"), *made = behind(list, "Archive created at", "\n");
            uint32_t tables = 0;
            Buf owners = { 0 };
            for (const char *p = list; *p;) {
                const char *end = until(p, '\n');
                if (*p != ';' && end > p) {
                    const char *hit = strstr(p, " TABLE DATA ");
                    if (hit && hit < end) tables++;
                    const char *own = end;
                    while (own > p && own[-1] != ' ') own--;
                    if (own < end) { buf_add(&owners, own, (size_t)(end - own)); buf_add(&owners, "\n", 1); }
                }
                p = *end ? end + 1 : end;
            }
            buf_add(&owners, "", 1);
            Result *who = result_new();
            const char *given[] = { owners.data };
            Statement q = { .sql = "select string_agg(distinct o, ', ') from unnest(string_to_array($1, E'\\n')) o where o <> '' and not exists (select from pg_roles where rolname = o)", .params = 1, .values = given, .expected = -1 };
            Request one = { .statements = 1, .list = &q, .flags = BQL_READ_ONLY };
            s->engine->run(s, &one, who);
            char count[16];
            snprintf(count, sizeof count, "%u", tables);
            text(r, "archive"); text(r, database); text(r, version); text(r, count); text(r, made); text(r, ""); text(r, "");
            text(r, who->status == BQL_OK ? cell_of(who, 0) : "");
            r->rows = 1;
            result_drop(who);
            free(owners.data);
            free(database); free(version); free(made);
        }
        free(list);
        drop_tools(all, k);
        return;
    }
    bool gz = n > 2 && t.in[0] == 0x1f && t.in[1] == 0x8b;
    rewind(t.f);
    if (gz) gunzip_all(start_more, start_take, &t);
    else { const uint8_t *data; for (size_t got; (got = start_more(&t, &data)) && start_take(&t, data, got);) {} }
    buf_add(&t.head, "", 1);
    const char *head = t.head.data;
    if (strlen(head) + 1 < t.head.len) result_fail(r, BQL_ERROR, "This is not a backup that can be read here.");
    else {
        bool pg = strstr(head, "-- PostgreSQL database dump") != NULL, my = strstr(head, "-- MySQL dump") || strstr(head, "-- MariaDB dump") || strstr(head, "MariaDB dump ");
        char *database = behind(head, "Database: ", "\n"), *version = behind(head, pg ? "-- Dumped from database version" : "-- Server version", " \t\n"), *chooses = pg ? behind(head, "\n\\connect ", "\n") : behind(head, "\nUSE `", "`");
        const char *ends = "";
        char tail[4096];
        if (!gz && (pg || my) && fseek(t.f, 0, SEEK_END) == 0) {
            long size = ftell(t.f);
            fseek(t.f, size > 4000 ? size - 4000 : 0, SEEK_SET);
            size_t m = fread(tail, 1, sizeof tail - 1, t.f);
            tail[m] = 0;
            ends = strstr(tail, "dump complete") || strstr(tail, "-- Dump completed") ? "yes" : "no";
        }
        text(r, "sql"); text(r, my ? database : ""); text(r, pg || my ? (*version == '\t' ? version + 1 : version) : ""); text(r, ""); text(r, ""); text(r, ends); text(r, chooses); text(r, "");
        r->rows = 1;
        free(database); free(version); free(chooses);
    }
    free(t.head.data);
    fclose(t.f);
}

void backup_run(Session *s, Request *q, Result *r) {
    const Statement *st = &q->list[0];
    Reach to = { 0 };
    if (s->engine->speaks == 's' && s->engine != &sqlite_engine) { result_fail(r, BQL_ERROR, "Only a file can be saved here."); return; }
    if (s->engine == &clickhouse_engine) {
        if (q->statements > 1) house_work(s, &q->list[1], r); else result_fail(r, BQL_ERROR, "ClickHouse makes its own backups.");
        return;
    }
    if (s->engine == &sqlserver_engine) { bak_run(s, q, r); return; }
    if (s->engine == &pg_engine) pg_reach(s, &to);
    else if (s->engine == &mysql_engine) mysql_reach(s, &to);
    else if (s->engine != &sqlite_engine && s->engine != &duck_engine) { result_fail(r, BQL_ERROR, "There are no backups of this."); return; }
    if (to.locked && (!strcmp(st->sql, "save") || !strcmp(st->sql, "restore"))) result_fail(r, BQL_ERROR, "mysqldump and mariadb-dump cannot open a client key with a passphrase. Use a key without one for backups.");
    else if (!strcmp(st->sql, "find")) find(&to, st, r);
    else if (!strcmp(st->sql, "look")) look(s, &to, st, r);
    else if (!strcmp(st->sql, "save")) save(s, &to, st, r);
    else if (!strcmp(st->sql, "restore")) restore(s, &to, q, r);
    else result_fail(r, BQL_ERROR, "There is nothing like this to do with a backup.");
    // The password was in there.
    for (Buf *b = &to.env; b; b = b == &to.env ? &to.options : NULL) { for (volatile char *p = b->data; p && p < b->data + b->len; p++) *p = 0; free(b->data); }
}
