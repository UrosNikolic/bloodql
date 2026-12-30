// Who has a DuckDB file open. DuckDB lets either many programs read a file or a single one write it, and an app that keeps a
// file open keeps everybody else out. So it is opened to read, opened to write only for a change, and let go when nobody
// here has asked for anything for a few seconds.
#include "duck.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

// How long a file stays open for the next question, how long another program may keep us out, and how long to wait for
// somebody here who holds on to the file. All in milliseconds.
enum { LINGER = 3000, PATIENCE = 3000, TURN = 10000 };

struct DuckFile {
    DuckFile *next;
    char *path;
    pthread_mutex_t lock;
    pthread_cond_t changed;
    void *db;
    DuckWay way;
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
}

static bool unneeded(const DuckFile *f) { return f->db && !f->working && !f->holding; }

// Lets go of files. It sleeps for as long as none is open that could be let go.
static void *watch(void *nothing) {
    pthread_mutex_lock(&files_lock);
    for (;;) {
        bool any = false;
        for (DuckFile *f = files; f; f = f->next) {
            pthread_mutex_lock(&f->lock);
            if (unneeded(f)) { if (now() - f->idle >= LINGER) shut(f); else any = true; }
            pthread_mutex_unlock(&f->lock);
        }
        struct timespec until;
        soon(&until, 500);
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

Duck *duck_join(Session *s) {
    Duck *d = calloc(1, sizeof *d);
    if (!d) abort();
    d->s = s;
    // The same file under another name is still the same file.
    char *path = realpath(s->target, NULL);
    if (!path) path = copy_text(s->target);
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
        // What an agent reads stays inside the database. This cannot be turned back on while the file is open.
        if (way == DUCK_GUARDED) duckdb_set_config(config, "enable_external_access", "false");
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
        if (!ok) {
            char why[1500];
            Result *own = result_new();
            duck_failure(own, duckdb_result_error(&said), NULL);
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

bool duck_begin(Duck *d, DuckWay way, Result *r) {
    DuckFile *f = d->file;
    int64_t until = now() + TURN;
    bool waits = false, ok = true;
    pthread_mutex_lock(&f->lock);
    for (;;) {
        if (d->s->cancelled || d->s->closing) { result_fail(r, BQL_CANCELLED, "Stopped."); ok = false; break; }
        // Whoever came first to change it gets it before somebody new starts to read, unless they hold on to it themselves.
        bool polite = f->waiting > (waits ? 1u : 0u) && !d->holds && f->working;
        if (f->db && fits(f->way, way) && !polite) break;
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
    if (ok && fresh && !prepare(d, r)) {
        pthread_mutex_lock(&f->lock);
        duckdb_disconnect(&d->con);
        d->con = NULL;
        pthread_mutex_unlock(&f->lock);
        ok = false;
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
