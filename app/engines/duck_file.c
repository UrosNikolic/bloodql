// Who has a DuckDB file open. DuckDB lets either many programs read a file or a single one write it, and an app that keeps a
// file open keeps everybody else out. So it is opened to read, opened to write only for a change, and let go when nobody
// here has asked for anything for a few seconds.
#include "duck.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

// How long a file stays open for the next question, and after a change, when nobody else could even read it. How long another
// program may keep us out, and how long to wait for somebody here who holds on to the file. All in milliseconds.
enum { LINGER = 3000, LINGER_WRITTEN = 500, PATIENCE = 3000, TURN = 10000 };

struct DuckFile {
    DuckFile *next;
    char *path;
    pthread_mutex_t lock;
    pthread_cond_t changed;
    void *db;
    DuckWay way;
    // Opened for an agent, and by now nothing outside of it can be reached any more.
    bool sealed;
    // Somebody copies or replaces the file as a whole, so nobody opens it.
    bool away;
    // How many are at work, how many hold on to it, and how many wait to have it another way.
    uint32_t users, working, holding, waiting;
    int64_t idle;
    Duck *all;
};

static pthread_mutex_t files_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t files_changed = PTHREAD_COND_INITIALIZER;
static DuckFile *files;
static bool watching;

static int64_t now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void soon(struct timespec *t, int ms) {
    clock_gettime(CLOCK_REALTIME, t);
    t->tv_nsec += (long)ms * 1000000;
    t->tv_sec += t->tv_nsec / 1000000000;
    t->tv_nsec %= 1000000000;
}

// With the lock of the file held, and nobody at work. DuckDB only lets go of a file once every connection to it is gone.
static void shut(DuckFile *f) {
    for (Duck *d = f->all; d; d = d->next) { if (d->con) duckdb_disconnect(&d->con); d->con = NULL; }
    if (f->db) duckdb_close(&f->db);
    f->db = NULL;
    f->way = DUCK_SHUT;
    f->sealed = false;
}

static bool unneeded(const DuckFile *f) { return f->db && !f->working && !f->holding; }

// Lets go of files. It sleeps for as long as none is open that could be let go.
static void *watch(void *nothing) {
    pthread_mutex_lock(&files_lock);
    for (;;) {
        bool any = false;
        for (DuckFile *f = files; f; f = f->next) {
            pthread_mutex_lock(&f->lock);
            if (unneeded(f)) { if (now() - f->idle >= (f->way == DUCK_WRITES ? LINGER_WRITTEN : LINGER)) shut(f); else any = true; }
            pthread_mutex_unlock(&f->lock);
        }
        struct timespec until;
        soon(&until, 250);
        if (any) pthread_cond_timedwait(&files_changed, &files_lock, &until);
        else pthread_cond_wait(&files_changed, &files_lock);
    }
    return nothing;
}

// Whether a file holds a database of DuckDB, which says so behind its first eight bytes. One that is open here is not touched,
// because closing it again would take away the lock that keeps other programs out.
uint32_t bql_duck_is(const uint8_t *text, uint64_t len) {
    char *given = copy_bytes(text, len), *path = realpath(given, NULL);
    free(given);
    if (!path) return 0;
    bool open = false;
    pthread_mutex_lock(&files_lock);
    for (DuckFile *f = files; f && !open; f = f->next) open = !strcmp(f->path, path);
    char start[12] = "";
    FILE *file = open ? NULL : fopen(path, "rb");
    if (file) { open = fread(start, 1, sizeof start, file) == sizeof start && !memcmp(start + 8, "DUCK", 4); fclose(file); }
    pthread_mutex_unlock(&files_lock);
    free(path);
    return open;
}

static Duck *join(Session *s, const char *target) {
    Duck *d = calloc(1, sizeof *d);
    if (!d) abort();
    d->s = s;
    // The same file under another name is still the same file.
    char *path = realpath(target, NULL);
    if (!path) path = copy_text(target);
    pthread_mutex_lock(&files_lock);
    DuckFile *f = files;
    while (f && strcmp(f->path, path)) f = f->next;
    if (!f) {
        f = calloc(1, sizeof *f);
        if (!f) abort();
        f->path = path;
        path = NULL;
        pthread_mutex_init(&f->lock, NULL);
        pthread_cond_init(&f->changed, NULL);
        f->next = files;
        files = f;
    }
    pthread_t thread;
    if (!watching && !pthread_create(&thread, NULL, watch, NULL)) { pthread_detach(thread); watching = true; }
    pthread_mutex_lock(&f->lock);
    f->users++;
    d->file = f;
    d->next = f->all;
    f->all = d;
    pthread_mutex_unlock(&f->lock);
    pthread_mutex_unlock(&files_lock);
    free(path);
    return d;
}

Duck *duck_join(Session *s) { return join(s, s->target); }

void duck_leave(Duck *d) {
    DuckFile *f = d->file;
    pthread_mutex_lock(&files_lock);
    pthread_mutex_lock(&f->lock);
    Duck **at = &f->all;
    while (*at != d) at = &(*at)->next;
    *at = d->next;
    if (d->con) duckdb_disconnect(&d->con);
    if (d->working) f->working--;
    if (d->holds) f->holding--;
    bool last = --f->users == 0;
    if (last) {
        shut(f);
        DuckFile **one = &files;
        while (*one != f) one = &(*one)->next;
        *one = f->next;
    }
    f->idle = now();
    pthread_cond_broadcast(&f->changed);
    pthread_mutex_unlock(&f->lock);
    pthread_cond_signal(&files_changed);
    pthread_mutex_unlock(&files_lock);
    if (last) {
        pthread_mutex_destroy(&f->lock);
        pthread_cond_destroy(&f->changed);
        free(f->path);
        free(f);
    }
    free(d);
}

static bool taken(const char *why) { return why && strstr(why, "Could not set lock on file"); }

// Why a file did not open, in words that say what to do.
static void say_why(const DuckFile *f, const char *why, Result *r) {
    char text[1400];
    struct stat about;
    const char *by = taken(why) ? strstr(why, "Conflicting lock is held in ") : NULL;
    if (by) {
        // "Conflicting lock is held in /usr/bin/python3 (PID 12)."
        by += strlen("Conflicting lock is held in ");
        const char *open = strstr(by, " (PID "), *name = by;
        for (const char *p = by; open && p < open; p++) if (*p == '/') name = p + 1;
        if (open) {
            snprintf(text, sizeof text, "%.*s has this file open, as process %d. DuckDB lets nobody else in while one program writes. Close the file there and try again.", (int)(open - name), name, atoi(open + 6));
            result_fail(r, BQL_LOST, text);
            return;
        }
    }
    if (taken(why)) { result_fail(r, BQL_LOST, "Another program has this file open. DuckDB lets nobody else in while one program writes. Close the file there and try again."); return; }
    if (stat(f->path, &about) != 0) {
        snprintf(text, sizeof text, errno == ENOENT ? "There is no file at %.1000s." : "The file at %.1000s cannot be reached.", f->path);
        result_fail(r, BQL_LOST, text);
    } else if (S_ISDIR(about.st_mode)) result_fail(r, BQL_LOST, "This is a folder and not a file.");
    else if (access(f->path, R_OK) != 0) result_fail(r, BQL_LOST, "You may not read this file.");
    else if (why && strstr(why, "not a valid DuckDB database file")) result_fail(r, BQL_LOST, "This is not a DuckDB file.");
    else {
        duck_failure(r, why ? why : "DuckDB could not open this file.", NULL);
        r->status = BQL_LOST;
    }
}

// A file without a single byte is where a new database begins. DuckDB does not take one, so it gets to make the file itself.
static void begin_file(const DuckFile *f) {
    void *db = NULL, *config = NULL;
    char *why = NULL;
    if (unlink(f->path) != 0) return;
    duckdb_create_config(&config);
    if (!duckdb_open_ext(f->path, &db, config, &why)) duckdb_close(&db);
    duckdb_destroy_config(&config);
    duckdb_free(why);
    // What was there before, when that did not work.
    if (access(f->path, F_OK) != 0) { FILE *empty = fopen(f->path, "w"); if (empty) fclose(empty); }
}

// With the lock of the file held. While it waits for another program it lets go of that.
static bool open_file(DuckFile *f, DuckWay way, const Session *s, Result *r) {
    struct stat about;
    // Opening must never make a file. Neither may a small mistake in a path.
    if (stat(f->path, &about) != 0 || S_ISDIR(about.st_mode)) { say_why(f, NULL, r); return false; }
    if (about.st_size == 0 && S_ISREG(about.st_mode) && way != DUCK_GUARDED) begin_file(f);
    int64_t until = now() + PATIENCE;
    for (;;) {
        void *config = NULL;
        char *why = NULL;
        duckdb_create_config(&config);
        // DuckDB would fetch programs by itself when a query needs one. A person is asked first.
        duckdb_set_config(config, "autoinstall_known_extensions", "false");
        if (way != DUCK_WRITES) duckdb_set_config(config, "access_mode", "READ_ONLY");
        bool ok = !duckdb_open_ext(f->path, &f->db, config, &why);
        duckdb_destroy_config(&config);
        if (ok) { f->way = way; return true; }
        f->db = NULL;
        bool again = taken(why) && now() < until && !s->cancelled && !s->closing;
        if (!again) say_why(f, why, r);
        duckdb_free(why);
        if (!again) return false;
        struct timespec next;
        soon(&next, 100);
        pthread_cond_timedwait(&f->changed, &f->lock, &next);
        // Somebody else here got it meanwhile.
        if (f->db) return true;
    }
}

static bool fits(DuckWay is, DuckWay wanted) { return is == wanted || (is == DUCK_WRITES && wanted == DUCK_READS); }

// What a person wants to run in every session runs again on every connection, because one goes away with the file.
static bool prepare(Duck *d, Result *r) {
    const Request *start = d->s->start;
    for (uint32_t i = 0; start && i < start->statements; i++) {
        DuckResult said;
        bool ok = !duckdb_query(d->con, start->list[i].sql, &said);
        const char *what = ok ? NULL : duckdb_result_error(&said);
        // Attached files belong to all connections together, so the second one finds them there.
        if (what && strstr(what, "already exists")) ok = true;
        // An agent has no way out any more, and what needed one was done by the first connection.
        if (what && d->file->sealed && strstr(what, "disabled by configuration")) ok = true;
        if (!ok) {
            char why[1500];
            Result *own = result_new();
            duck_failure(own, what, NULL);
            snprintf(why, sizeof why, "What runs after connecting did not work. %.1300s", own->error);
            result_drop(own);
            result_fail(r, BQL_LOST, why);
            free(r->code);
            r->code = copy_text("start");
        }
        duckdb_destroy_result(&said);
        if (!ok) return false;
    }
    return true;
}

// What an agent reads stays inside the database. DuckDB lets nobody turn this back while the file is open. The second one also
// covers the file itself, whose raw bytes would show what is hidden.
static bool seal(Duck *d, Result *r) {
    static const char *const LINES[] = { "set enable_external_access = false", "set disabled_filesystems = 'LocalFileSystem'" };
    bool ok = true;
    for (size_t i = 0; ok && i < 2; i++) {
        DuckResult said;
        ok = !duckdb_query(d->con, LINES[i], &said);
        duckdb_destroy_result(&said);
    }
    if (!ok) result_fail(r, BQL_LOST, "This version of DuckDB cannot keep an agent inside the file.");
    return ok;
}

bool duck_begin(Duck *d, DuckWay way, Result *r) {
    DuckFile *f = d->file;
    int64_t until = now() + TURN;
    bool waits = false, ok = true;
    pthread_mutex_lock(&f->lock);
    for (;;) {
        if (d->s->cancelled || d->s->closing) { result_fail(r, BQL_CANCELLED, "Stopped."); ok = false; break; }
        // Whoever came first to change it gets it before somebody new starts to read, unless they hold on to it themselves.
        bool polite = f->waiting > (waits ? 1u : 0u) && !d->holds && f->working;
        // The first one to open it for an agent closes the ways out before anybody else starts.
        bool open = f->way == DUCK_GUARDED && !f->sealed && f->working;
        if (f->db && fits(f->way, way) && !polite && !open && !f->away) break;
        if (!f->working && !f->holding) {
            if (f->db && !fits(f->way, way)) shut(f);
            if (!f->db && !open_file(f, way, d->s, r)) { ok = false; break; }
            continue;
        }
        if (!waits) { waits = true; f->waiting++; }
        if (!f->working && now() >= until) {
            result_fail(r, BQL_ERROR, d->s->agent ? "A person is in the middle of a change in this file. Try again when it is kept or taken back."
                                                  : "Another tab holds on to this file with an open transaction or a temporary table. Finish there first.");
            ok = false;
            break;
        }
        struct timespec next;
        soon(&next, 200);
        pthread_cond_timedwait(&f->changed, &f->lock, &next);
    }
    if (waits) { f->waiting--; pthread_cond_broadcast(&f->changed); }
    if (ok) {
        f->working++;
        d->working = true;
    }
    bool fresh = ok && !d->con;
    if (fresh && duckdb_connect(f->db, &d->con)) { d->con = NULL; result_fail(r, BQL_LOST, "DuckDB gave no connection to this file."); ok = false; }
    pthread_mutex_unlock(&f->lock);
    bool guard = fresh && way == DUCK_GUARDED && !f->sealed;
    if (ok && fresh) {
        ok = prepare(d, r) && (!guard || seal(d, r));
        pthread_mutex_lock(&f->lock);
        if (!ok) { duckdb_disconnect(&d->con); d->con = NULL; }
        else if (guard) { f->sealed = true; pthread_cond_broadcast(&f->changed); }
        pthread_mutex_unlock(&f->lock);
    }
    if (!ok && d->working) duck_done(d);
    return ok;
}

void duck_done(Duck *d) {
    DuckFile *f = d->file;
    pthread_mutex_lock(&f->lock);
    if (d->working) f->working--;
    d->working = false;
    // Counted anew, since a transaction can have ended or begun.
    f->holding = 0;
    for (Duck *one = f->all; one; one = one->next) f->holding += one->holds;
    f->idle = now();
    pthread_cond_broadcast(&f->changed);
    pthread_mutex_unlock(&f->lock);
    pthread_mutex_lock(&files_lock);
    pthread_cond_signal(&files_changed);
    pthread_mutex_unlock(&files_lock);
}

void duck_stop(Duck *d) {
    DuckFile *f = d->file;
    pthread_mutex_lock(&f->lock);
    if (d->working && d->con) duckdb_interrupt(d->con);
    pthread_cond_broadcast(&f->changed);
    pthread_mutex_unlock(&f->lock);
}

// ---- the file as a whole

// Everybody else here is out of the file and it is closed, with nothing of it left in the log beside it.
static bool duck_alone(Duck *d, Result *r) {
    DuckFile *f = d->file;
    char log[1100];
    struct stat about;
    snprintf(log, sizeof log, "%s.wal", f->path);
    bool late = stat(log, &about) == 0 && about.st_size > 0;
    if (d->holds) { result_fail(r, BQL_ERROR, "Keep or take back the open transaction first."); return false; }
    if (!duck_begin(d, late ? DUCK_WRITES : DUCK_READS, r)) return false;
    int64_t until = now() + TURN;
    pthread_mutex_lock(&f->lock);
    while (f->working > 1 || f->holding || f->away) {
        if (d->s->cancelled || d->s->closing || now() >= until) {
            pthread_mutex_unlock(&f->lock);
            result_fail(r, d->s->cancelled ? BQL_CANCELLED : BQL_ERROR, d->s->cancelled ? "Stopped." : "Another tab is still working with this file. Finish there first.");
            duck_done(d);
            return false;
        }
        struct timespec next;
        soon(&next, 100);
        pthread_cond_timedwait(&f->changed, &f->lock, &next);
    }
    f->away = true;
    pthread_mutex_unlock(&f->lock);
    if (late) { DuckResult said; duckdb_query(d->con, "checkpoint", &said); duckdb_destroy_result(&said); }
    pthread_mutex_lock(&f->lock);
    shut(f);
    pthread_mutex_unlock(&f->lock);
    if (stat(log, &about) != 0 || about.st_size == 0) return true;
    result_fail(r, BQL_ERROR, "The last changes of this file are still in the log beside it, and they could not be written into it.");
    pthread_mutex_lock(&f->lock);
    f->away = false;
    pthread_mutex_unlock(&f->lock);
    duck_done(d);
    return false;
}

static void duck_everybody(Duck *d) {
    pthread_mutex_lock(&d->file->lock);
    d->file->away = false;
    pthread_mutex_unlock(&d->file->lock);
    duck_done(d);
}

// Every byte of a file, while no other program can write to it. The new one is only for its owner.
static bool copy_file(Session *s, const char *from, const char *to, Result *r) {
    enum { PIECE = 1 << 20 };
    int in = open(from, O_RDONLY | O_CLOEXEC), out = -1;
    struct flock wants = { .l_type = F_RDLCK, .l_whence = SEEK_SET };
    struct stat about;
    bool ok = false;
    char why[1200];
    if (in < 0 || fstat(in, &about) != 0) { snprintf(why, sizeof why, "%s could not be read.", from); result_fail(r, BQL_ERROR, why); }
    else if (fcntl(in, F_SETLK, &wants) != 0) result_fail(r, BQL_ERROR, "Another program is writing to this file. Try again when it is done.");
    else if ((out = open(to, O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, 0600)) < 0) { snprintf(why, sizeof why, "%s could not be written. %s.", to, strerror(errno)); result_fail(r, BQL_ERROR, why); }
    else {
        char *piece = malloc(PIECE);
        if (!piece) abort();
        uint64_t done = 0;
        ssize_t n = 0;
        ok = true;
        while (ok && !s->cancelled && !s->closing && (n = read(in, piece, PIECE)) > 0) {
            for (ssize_t at = 0, w; ok && at < n; at += w) if ((w = write(out, piece + at, (size_t)(n - at))) <= 0) { ok = false; break; }
            done += (uint64_t)n;
            // Parts of a thousand, like every other backup of a file.
            s->seen_bytes = done;
            s->seen_rows = about.st_size ? done * 1000 / (uint64_t)about.st_size : 1000;
        }
        if (!ok || n < 0) { result_fail(r, BQL_ERROR, strerror(errno)); ok = false; }
        else if (s->cancelled || s->closing) { result_fail(r, BQL_CANCELLED, "Stopped."); ok = false; }
        free(piece);
    }
    if (out >= 0) {
        ok = fsync(out) == 0 && ok;
        ok = close(out) == 0 && ok;
        if (!ok) { unlink(to); if (r->status == BQL_OK) result_fail(r, BQL_ERROR, "The copy could not be finished."); }
    }
    if (in >= 0) close(in);
    return ok;
}

bool duck_save(Duck *d, const char *to, Result *r) {
    if (!duck_alone(d, r)) return false;
    bool ok = copy_file(d->s, d->file->path, to, r);
    duck_everybody(d);
    return ok;
}

// Whether DuckDB opens this file and finds its tables.
static bool reads(const char *path, Result *r) {
    void *db = NULL, *con = NULL, *config = NULL;
    char *why = NULL;
    duckdb_create_config(&config);
    duckdb_set_config(config, "access_mode", "READ_ONLY");
    bool ok = !duckdb_open_ext(path, &db, config, &why);
    if (ok && !duckdb_connect(db, &con)) {
        DuckResult said;
        ok = !duckdb_query(con, "select count(*) from duckdb_tables()", &said);
        duckdb_destroy_result(&said);
        duckdb_disconnect(&con);
    }
    if (ok) duckdb_close(&db);
    duckdb_destroy_config(&config);
    if (!ok) {
        char text[1400];
        snprintf(text, sizeof text, "This file could not be opened, so nothing was changed. %.1200s", why ? why : "");
        result_fail(r, BQL_ERROR, text);
    }
    duckdb_free(why);
    return ok;
}

char *duck_replace(Duck *d, const char *from, Result *r) {
    DuckFile *f = d->file;
    size_t room = strlen(f->path) + 32;
    char *part = malloc(room), *kept = malloc(room);
    if (!part || !kept) abort();
    snprintf(part, room, "%s.part", f->path);
    snprintf(kept, room, "%s.before", f->path);
    for (int i = 2; access(kept, F_OK) == 0 && i < 1000; i++) snprintf(kept, room, "%s.before%d", f->path, i);
    unlink(part);
    // Closing a file that is also open in another window would let other programs write to it there. So that window
    // waits, and what is only in the log beside the file comes along.
    Duck *source = join(d->s, from);
    char log[1100];
    snprintf(log, sizeof log, "%s.wal", source->file->path);
    pthread_mutex_lock(&source->file->lock);
    bool shared = source->file->users > 1 || access(log, F_OK) == 0;
    pthread_mutex_unlock(&source->file->lock);
    bool ok = source->file != f, still = false;
    if (!ok) result_fail(r, BQL_ERROR, "This is the file that is open. Choose a backup of it.");
    if (ok && shared) ok = still = duck_alone(source, r);
    ok = ok && copy_file(d->s, from, part, r);
    if (still) duck_everybody(source);
    duck_leave(source);
    ok = ok && reads(part, r);
    if (ok && (ok = duck_alone(d, r))) {
        struct stat about;
        if (stat(f->path, &about) == 0) chmod(part, about.st_mode & 0777);
        // Both names change in one step each, so there is a whole file under this name or under the other at any moment.
        ok = rename(f->path, kept) == 0;
        if (ok && rename(part, f->path) != 0) { rename(kept, f->path); ok = false; }
        if (!ok) result_fail(r, BQL_ERROR, strerror(errno));
        duck_everybody(d);
    }
    if (!ok) { unlink(part); free(kept); kept = NULL; }
    free(part);
    return kept;
}
