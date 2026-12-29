// SQLite on this computer or on another one. See `far.h`.
// Every database that is reached through the same ssh shares one line, so a person signs in once. A thread listens to the
// line and hands each answer to the session that waits for it.
#include "far.h"
#include "asking.h"
#include "pack.h"
#include "helper.h"
#include "process.h"
#include "tunnel.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

typedef struct Frame { struct Frame *next; uint32_t len; char data[]; } Frame;

typedef struct Far {
    struct Far *next;
    char *key;
    Pipes ssh;
    // The sessions that use it, and the thread that listens.
    uint32_t users;
    enum { OPENING, OPEN, FAILED, GIVEN_UP } state;
    char *why;
    // Nothing more comes, or nobody wants anything more.
    bool broken, over;
    Seat *seats;
    // Held while something is written, so two requests never mix.
    pthread_mutex_t mouth;
} Far;

struct Seat {
    Seat *next;
    Far *far;
    uint32_t number, statements;
    Frame *first, *last;
    pthread_cond_t came;
    // How the last call went.
    int rc, extended, offset;
    bool free;
    int64_t changes;
    char *error;
    // Something was being saved when the line broke.
    bool saving;
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static Far *lines;
static uint32_t numbers;

static const char MAGIC[] = "\nBLOODQL 1\n";

static void *room(size_t n) { void *p = calloc(1, n ? n : 1); if (!p) abort(); return p; }

static int64_t seconds(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec;
}

// ---- the line

static bool write_all(int fd, const char *p, size_t n) {
    while (n) {
        ssize_t k = write(fd, p, n);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) return false;
        p += k;
        n -= (size_t)k;
    }
    return true;
}

// Writes one word without ever waiting. When there is no room for it, the line has other worries.
static void whisper(Far *f, uint32_t seat, char word) {
    char out[9];
    uint32_t n = 1;
    memcpy(out, &n, 4);
    memcpy(out + 4, &seat, 4);
    out[8] = word;
    if (pthread_mutex_trylock(&f->mouth) != 0) return;
    struct pollfd p = { .fd = f->ssh.in, .events = POLLOUT };
    if (f->ssh.in >= 0 && poll(&p, 1, 0) > 0 && !(p.revents & (POLLERR | POLLHUP))) { ssize_t k = write(f->ssh.in, out, sizeof out); (void)k; }
    pthread_mutex_unlock(&f->mouth);
}

static void far_free(Far *f) {
    pthread_mutex_destroy(&f->mouth);
    free(f->key);
    free(f->why);
    free(f);
}

// Takes one user away. The lock is held. The last session closes the line, and the thread that listens cleans up.
static void far_leave(Far *f) {
    if (--f->users) {
        if (f->users > 1 || f->state != OPEN || f->over) return;
        f->over = true;
        for (Far **at = &lines; *at; at = &(*at)->next) if (*at == f) { *at = f->next; break; }
        pthread_mutex_lock(&f->mouth);
        if (f->ssh.in >= 0) close(f->ssh.in);
        f->ssh.in = -1;
        pthread_mutex_unlock(&f->mouth);
        return;
    }
    for (Far **at = &lines; *at; at = &(*at)->next) if (*at == f) { *at = f->next; break; }
    far_free(f);
}

// Reads `n` bytes, and says a word every ten seconds, by which the other side knows that somebody is still here.
static bool hear(Far *f, char *p, size_t n, int64_t *said, int64_t *ended) {
    while (n) {
        int64_t now = seconds();
        if (now - *said >= 10) { whisper(f, 0, '.'); *said = now; }
        pthread_mutex_lock(&lock);
        bool over = f->over;
        pthread_mutex_unlock(&lock);
        if (over && !*ended) *ended = now;
        // It had time to let go of the files. A line that broke would keep ssh for longer.
        if (*ended && now - *ended > 15) return false;
        struct pollfd w = { .fd = f->ssh.out, .events = POLLIN };
        int got = poll(&w, 1, 2000);
        if (got < 0 && errno != EINTR) return false;
        if (got <= 0) continue;
        ssize_t k = read(f->ssh.out, p, n);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) return false;
        p += k;
        n -= (size_t)k;
    }
    return true;
}

static void *far_main(void *arg) {
    Far *f = arg;
    int64_t said = seconds(), ended = 0;
    for (;;) {
        uint32_t head[2];
        if (!hear(f, (char *)head, sizeof head, &said, &ended) || head[0] > 1200u << 20) break;
        Frame *in = malloc(sizeof *in + head[0] + 1);
        if (!in) break;
        in->next = NULL;
        in->len = head[0];
        in->data[head[0]] = 0;
        if (!hear(f, in->data, head[0], &said, &ended)) { free(in); break; }
        pthread_mutex_lock(&lock);
        Seat *s = f->seats;
        while (s && s->number != head[1]) s = s->next;
        if (s) {
            if (s->last) s->last->next = in; else s->first = in;
            s->last = in;
            pthread_cond_signal(&s->came);
        }
        pthread_mutex_unlock(&lock);
        if (!s) free(in);
    }
    pthread_mutex_lock(&lock);
    f->broken = true;
    for (Seat *s = f->seats; s; s = s->next) pthread_cond_signal(&s->came);
    pthread_mutex_unlock(&lock);
    // A write that waits for room ends once ssh is gone.
    if (f->ssh.pid > 0 && waitpid(f->ssh.pid, NULL, WNOHANG) == 0) kill(f->ssh.pid, SIGTERM);
    pthread_mutex_lock(&f->mouth);
    end_pipes(&f->ssh);
    pthread_mutex_unlock(&f->mouth);
    pthread_mutex_lock(&lock);
    f->over = true;
    far_leave(f);
    pthread_mutex_unlock(&lock);
    return NULL;
}

static bool far_fail(Session *s, Result *r, const char *why) {
    (void)s;
    result_fail(r, BQL_LOST, why);
    free(r->code);
    r->code = copy_text("ssh");
    return false;
}

// Starts ssh with the helper on the other end, and waits until that one answers.
static bool far_start(Session *s, Far *f, char *why, size_t cap, bool *left) {
    char where[600], port[8], way[900], secret[300] = "", size[32];
    if (!ssh_place(s->ssh, where, sizeof where, port, sizeof port)) { snprintf(why, cap, "The SSH server is not written as user@host."); return false; }
    SshMore more;
    if (!ssh_more(s, &more, why, cap)) return false;
    snprintf(way, sizeof way, "%s|%s", s->ssh, s->ssh_key);
    if (*s->secret) snprintf(secret, sizeof secret, "%.280s#ssh", s->secret);
    Asking *ask = asking_open(s->window, s->ssh, way, secret, s->ssh_agent, *more.jump);
    const char *args[32];
    int n = 0, errors = -1;
    args[n++] = "ssh";
    args[n++] = "-T";
    args[n++] = "-o"; args[n++] = "ConnectTimeout=10";
    args[n++] = "-o"; args[n++] = "ServerAliveInterval=15";
    args[n++] = "-o"; args[n++] = "ClearAllForwardings=yes";
    args[n++] = "-o"; args[n++] = "RemoteCommand=none";
    if (*s->ssh_key) { args[n++] = "-i"; args[n++] = s->ssh_key; }
    if (*port) { args[n++] = "-p"; args[n++] = port; }
    if (*more.jump) { args[n++] = "-J"; args[n++] = more.jump; }
    if (*more.agent) { args[n++] = "-o"; args[n++] = more.agent; }
    args[n++] = "--";
    args[n++] = where;
    // Every shell reads this the same way. The helper itself follows on its input.
    args[n++] = "exec python3 -c 'import sys;b=sys.stdin.buffer;exec(compile(b.read(int(b.readline())),\"bloodql\",\"exec\"))'";
    args[n] = NULL;
    f->ssh = start_talk(args, asking_env(ask), &errors);
    snprintf(size, sizeof size, "%zu\n", sizeof helper - 1);
    bool gone = f->ssh.pid < 0, ready = false, told = false;
    char said[1500] = "", heard[4000];
    size_t len = 0, have = 0;
    // The time a person needs to answer does not count.
    for (int tries = 0; !gone && !ready && !*left && tries < 800; tries++) {
        if (!told) {
            // It is smaller than what a pipe holds, so this does not wait either.
            told = true;
            if (!write_all(f->ssh.in, size, strlen(size)) || !write_all(f->ssh.in, helper, sizeof helper - 1)) gone = true;
        }
        struct pollfd p[2] = { { .fd = errors, .events = POLLIN }, { .fd = f->ssh.out, .events = POLLIN } };
        if (poll(p, 2, 25) > 0) {
            if (p[0].revents) {
                ssize_t got = read(errors, said + len, sizeof said - 1 - len);
                if (got <= 0) { close(errors); errors = -1; }
                else { len += (size_t)got; said[len] = 0; if (len > sizeof said - 200) { memmove(said, said + 700, len - 699); len -= 700; } }
            }
            if (p[1].revents) {
                // The shell over there may greet somebody first.
                if (have > sizeof heard / 2) { memmove(heard, heard + have - 64, 64); have = 64; }
                ssize_t got = read(f->ssh.out, heard + have, sizeof heard - have);
                if (got <= 0) gone = true; else have += (size_t)got;
                size_t m = sizeof MAGIC - 1;
                ready = have >= m && !memcmp(heard + have - m, MAGIC, m);
            }
        }
        if (asking_step(ask)) tries = 0;
        *left = ssh_leaving(s);
    }
    if (gone && errors >= 0) {
        // What it said last may still be on its way.
        struct pollfd p = { .fd = errors, .events = POLLIN };
        while (len < sizeof said - 1 && poll(&p, 1, 300) > 0) {
            ssize_t got = read(errors, said + len, sizeof said - 1 - len);
            if (got <= 0) break;
            len += (size_t)got;
            said[len] = 0;
        }
    }
    if (ready) asking_worked(ask);
    else if (strstr(said, "has no SQLite")) snprintf(why, cap, "The python3 on that computer has no SQLite, which opens the file there. Its package is often called python3 or libsqlite3-0.");
    else if (strstr(said, "python3") && (strstr(said, "not found") || strstr(said, "No such file") || strstr(said, "nknown command"))) snprintf(why, cap, "There is no python3 on that computer. BloodQL opens the file there with it, and saves nothing on it.");
    else if (strstr(said, "SyntaxError") || strstr(said, "Traceback")) snprintf(why, cap, "The python3 on that computer is too old. It has to be 3.6 or newer.");
    else ssh_explain(why, cap, said, ask);
    asking_close(ask);
    Program quiet = { -1, -1, errors, -1, false };
    hush_program(&quiet);
    if (quiet.errors >= 0) close(quiet.errors);
    if (!ready) {
        if (f->ssh.pid > 0) kill(f->ssh.pid, SIGTERM);
        end_pipes(&f->ssh);
    }
    return ready;
}

// The line to the computer of this session, which is shared.
static Far *far_open(Session *s, Result *r) {
    char name[2700];
    snprintf(name, sizeof name, "%s|%s|%.600s|%.300s", s->ssh, s->ssh_key, s->ssh_jump ? s->ssh_jump : "", s->ssh_agent ? s->ssh_agent : "");
    pthread_mutex_lock(&lock);
    for (Far *f = lines; f; ) {
        if (strcmp(f->key, name) || f->broken || f->over || f->state > OPEN) { f = f->next; continue; }
        f->users++;
        while (f->state == OPENING) pthread_cond_wait(&changed, &lock);
        if (f->state == OPEN) { pthread_mutex_unlock(&lock); return f; }
        bool again = f->state == GIVEN_UP;
        if (!again) far_fail(s, r, f->why);
        far_leave(f);
        if (!again) { pthread_mutex_unlock(&lock); return NULL; }
        f = lines;
    }
    Far *f = room(sizeof *f);
    f->key = copy_text(name);
    f->ssh = (Pipes){ -1, -1, -1 };
    f->users = 1;
    pthread_mutex_init(&f->mouth, NULL);
    f->next = lines;
    lines = f;
    pthread_mutex_unlock(&lock);

    char why[1700] = "";
    bool left = false, ready = far_start(s, f, why, sizeof why, &left);
    pthread_mutex_lock(&lock);
    if (ready) {
        pthread_t thread;
        pthread_attr_t attr;
        pthread_attr_init(&attr);
        pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
        pthread_attr_setstacksize(&attr, 256u << 10);
        f->users++;
        if (pthread_create(&thread, &attr, far_main, f) != 0) abort();
        pthread_attr_destroy(&attr);
    }
    f->state = ready ? OPEN : left ? GIVEN_UP : FAILED;
    if (!ready) f->why = copy_text(why);
    pthread_cond_broadcast(&changed);
    if (!ready) { far_fail(s, r, why); far_leave(f); f = NULL; }
    pthread_mutex_unlock(&lock);
    return f;
}

// ---- one database there

static Seat *seat_open(Far *f) {
    Seat *s = room(sizeof *s);
    pthread_cond_init(&s->came, NULL);
    s->far = f;
    s->free = true;
    s->offset = -1;
    pthread_mutex_lock(&lock);
    s->number = ++numbers;
    s->next = f->seats;
    f->seats = s;
    pthread_mutex_unlock(&lock);
    return s;
}

static void seat_close(Seat *s) {
    Far *f = s->far;
    pthread_mutex_lock(&lock);
    for (Seat **at = &f->seats; *at; at = &(*at)->next) if (*at == s) { *at = s->next; break; }
    for (Frame *a = s->first; a; ) { Frame *next = a->next; free(a); a = next; }
    far_leave(f);
    pthread_mutex_unlock(&lock);
    pthread_cond_destroy(&s->came);
    free(s->error);
    free(s);
}

static void put(Buf *b, const void *p, size_t n) { buf_add(b, p, n); }
static void put_number(Buf *b, uint32_t n) { buf_add(b, (const char *)&n, 4); }
static void put_text(Buf *b, const char *p, size_t n) { put_number(b, (uint32_t)n); buf_add(b, p, n); }

// Starts a request. Its length is filled in when it is sent.
static Buf ask(const Seat *s, char op) {
    Buf b = { 0 };
    put_number(&b, 0);
    put_number(&b, s->number);
    put(&b, &op, 1);
    return b;
}

static bool lost(Seat *s) {
    s->rc = SQLITE_IOERR;
    s->extended = SQLITE_IOERR;
    s->offset = -1;
    s->free = true;
    free(s->error);
    s->error = copy_text(s->saving ? "The line to the other computer broke while this was being saved. It is either there as a whole or not at all, so look before you save it again." : "The line to the other computer broke. What was not saved yet was taken back there.");
    return false;
}

static bool tell(Seat *s, Buf *b) {
    uint32_t n = (uint32_t)(b->len - 8);
    memcpy(b->data, &n, 4);
    pthread_mutex_lock(&s->far->mouth);
    bool ok = s->far->ssh.in >= 0 && write_all(s->far->ssh.in, b->data, b->len);
    pthread_mutex_unlock(&s->far->mouth);
    free(b->data);
    *b = (Buf){ 0 };
    return ok;
}

// What an answer still has to say.
typedef struct { Frame *frame; const char *p, *end; } Answer;

static bool take(Answer *a, void *to, size_t n) {
    if ((size_t)(a->end - a->p) < n) { memset(to, 0, n); a->p = a->end; return false; }
    memcpy(to, a->p, n);
    a->p += n;
    return true;
}
static uint32_t take_number(Answer *a) { uint32_t n; take(a, &n, 4); return n; }
static char *take_text(Answer *a) {
    uint32_t n = take_number(a);
    if ((size_t)(a->end - a->p) < n) n = (uint32_t)(a->end - a->p);
    char *out = room((size_t)n + 1);
    memcpy(out, a->p, n);
    a->p += n;
    return out;
}

// Waits for the next answer, and takes how it went out of it.
static bool listen_to(Seat *s, Answer *a) {
    pthread_mutex_lock(&lock);
    while (!s->first && !s->far->broken) pthread_cond_wait(&s->came, &lock);
    Frame *in = s->first;
    if (in) { s->first = in->next; if (!s->first) s->last = NULL; }
    pthread_mutex_unlock(&lock);
    if (!in) return lost(s);
    *a = (Answer){ in, in->data, in->data + in->len };
    uint8_t is_free;
    int32_t rc, extended, offset;
    take(a, &rc, 4);
    take(a, &extended, 4);
    take(a, &offset, 4);
    take(a, &is_free, 1);
    take(a, &s->changes, 8);
    s->rc = rc;
    s->extended = extended;
    s->offset = offset;
    s->free = is_free != 0;
    free(s->error);
    s->error = take_text(a);
    return true;
}

static bool call(Seat *s, Buf *b, Answer *a) { return tell(s, b) ? listen_to(s, a) : lost(s); }

static void over(Answer *a) { free(a->frame); a->frame = NULL; }

// ---- what the engine calls

#define LITE_MOVED "The file was moved, deleted or replaced since it was opened, so nothing was saved."

const char *lite_plain(const Lite *db) {
    switch (lite_errcode(db) & 255) {
        case SQLITE_NOTADB: return "This is not a SQLite file, or it is encrypted.";
        case SQLITE_CORRUPT: return "The file is damaged, so SQLite cannot read all of it.";
        // A connection that was told to only read says the same, though the file could be written.
        case SQLITE_READONLY: if (db->here && !db->moved && sqlite3_db_readonly(db->here, "main") == 1) return "You may only read this file, so nothing was saved.";
    }
    return lite_errmsg(db);
}

Lite *lite_open(Session *s, Result *r) {
    Lite *db = room(sizeof *db);
    if (*s->ssh) {
        Far *f = far_open(s, r);
        if (!f) { free(db); return NULL; }
        db->there = seat_open(f);
        Buf b = ask(db->there, 'O');
        put_text(&b, s->target, strlen(s->target));
        put(&b, "", 1);
        Answer a;
        bool ok = call(db->there, &b, &a);
        if (ok) over(&a);
        if (ok && db->there->rc == SQLITE_OK) return db;
        result_fail(r, BQL_LOST, lite_plain(db));
        lite_close(db);
        return NULL;
    }
    // A missing file is an error. Opening must never create one.
    int rc = sqlite3_open_v2(s->target, &db->here, SQLITE_OPEN_READWRITE | SQLITE_OPEN_NOMUTEX | SQLITE_OPEN_URI, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_exec(db->here, "SELECT count(*) FROM sqlite_master", NULL, NULL, NULL);
    if (rc == SQLITE_OK) { sqlite3_busy_timeout(db->here, 5000); return db; }
    // Its own words do not say what is wrong with the path.
    if (rc == SQLITE_CANTOPEN && strncmp(s->target, "file:", 5) && access(s->target, F_OK) != 0 && errno == ENOENT) {
        char said[1100];
        snprintf(said, sizeof said, "There is no file at %.1000s.", s->target);
        result_fail(r, BQL_LOST, said);
    } else {
        struct stat about;
        bool there = strncmp(s->target, "file:", 5) && stat(s->target, &about) == 0;
        result_fail(r, BQL_LOST, !db->here ? "Out of memory." : there && S_ISDIR(about.st_mode) ? "This is a folder and not a file." : there && access(s->target, R_OK) != 0 ? "You may not read this file." : lite_plain(db));
    }
    lite_close(db);
    return NULL;
}

void lite_close(Lite *db) {
    if (!db) return;
    if (db->there) {
        Buf b = ask(db->there, 'X');
        tell(db->there, &b);
        seat_close(db->there);
    } else sqlite3_close_v2(db->here);
    free(db);
}

void lite_stop(Lite *db) { if (db->there) whisper(db->there->far, db->there->number, '!'); else sqlite3_interrupt(db->here); }

void lite_cut(Lite *db) {
    if (!db->there) return;
    pthread_mutex_lock(&lock);
    Far *f = db->there->far;
    if (f->state == OPEN && !f->broken && f->ssh.pid > 0) kill(f->ssh.pid, SIGKILL);
    pthread_mutex_unlock(&lock);
}

bool lite_lost(const Lite *db) {
    if (!db->there) return false;
    pthread_mutex_lock(&lock);
    bool yes = db->there->far->broken && !db->there->first;
    pthread_mutex_unlock(&lock);
    return yes;
}

// SQLite goes on with the file it opened, also when that has no name any more. Whatever is saved then is gone.
static bool moved(Lite *db) {
    int yes = 0;
    db->moved = sqlite3_file_control(db->here, "main", SQLITE_FCNTL_HAS_MOVED, &yes) == SQLITE_OK && yes;
    return db->moved;
}

int lite_exec(Lite *db, const char *sql) {
    if (!db->there) return strcmp(sql, "ROLLBACK") && moved(db) ? SQLITE_READONLY_DBMOVED : sqlite3_exec(db->here, sql, NULL, NULL, NULL);
    Seat *s = db->there;
    Buf b = ask(s, 'E');
    put_text(&b, sql, strlen(sql));
    Answer a;
    s->saving = !strcmp(sql, "COMMIT");
    if (call(s, &b, &a)) over(&a);
    s->saving = false;
    return s->rc;
}

void lite_tell(Lite *db, const char *sql) {
    if (!db->there) { sqlite3_exec(db->here, sql, NULL, NULL, NULL); return; }
    Buf b = ask(db->there, 'e');
    put_text(&b, sql, strlen(sql));
    tell(db->there, &b);
}

void lite_attach_limit(Lite *db, int most) {
    if (!db->there) { sqlite3_limit(db->here, SQLITE_LIMIT_ATTACHED, most); return; }
    Buf b = ask(db->there, 'l');
    put_number(&b, (uint32_t)most);
    tell(db->there, &b);
}

bool lite_autocommit(const Lite *db) { return db->there ? db->there->free : sqlite3_get_autocommit(db->here) != 0; }
int64_t lite_changes(const Lite *db) { return db->there ? db->there->changes : sqlite3_total_changes64(db->here); }
const char *lite_errmsg(const Lite *db) { return db->there ? db->there->error ? db->there->error : "" : db->moved ? LITE_MOVED : sqlite3_errmsg(db->here); }
int lite_errcode(const Lite *db) { return db->there ? db->there->rc : db->moved ? SQLITE_READONLY_DBMOVED : sqlite3_errcode(db->here); }
int lite_extended(const Lite *db) { return db->there ? db->there->extended : db->moved ? SQLITE_READONLY_DBMOVED : sqlite3_extended_errcode(db->here); }
int lite_offset(const Lite *db) { return db->there ? db->there->offset : sqlite3_error_offset(db->here); }

int lite_prepare(Lite *db, const char *sql, LiteStmt **out, const char **rest) {
    *out = NULL;
    if (!db->there) {
        if (moved(db)) return SQLITE_READONLY_DBMOVED;
        sqlite3_stmt *stmt = NULL;
        int rc = sqlite3_prepare_v2(db->here, sql, -1, &stmt, rest);
        if (stmt) { *out = room(sizeof **out); (*out)->db = db; (*out)->here = stmt; }
        return rc;
    }
    Seat *s = db->there;
    uint32_t number = ++s->statements;
    Buf b = ask(s, 'P');
    put_number(&b, number);
    put_text(&b, sql, strlen(sql));
    Answer a;
    if (!call(s, &b, &a)) return s->rc;
    uint32_t told = take_number(&a);
    uint8_t is, reads;
    take(&a, &is, 1);
    take(&a, &reads, 1);
    uint32_t params = take_number(&a), columns = take_number(&a);
    // SQLite has fewer of both, so this is not what our program there answers.
    if (params > 65535 || columns > 65535) { over(&a); lost(s); return s->rc; }
    if (rest) *rest = sql + (told <= strlen(sql) ? told : strlen(sql));
    if (is && s->rc == SQLITE_OK) {
        LiteStmt *st = *out = room(sizeof *st);
        st->db = db;
        st->number = number;
        st->params = params;
        st->columns = columns;
        st->reads = reads != 0;
        st->bound = true;
        st->names = room(((size_t)params + columns * 4u) * sizeof *st->names);
        st->binds = room((size_t)params * sizeof *st->binds);
        st->row = room((size_t)columns * sizeof *st->row);
        for (uint32_t i = 0; i < params + columns * 4u; i++) st->names[i] = take_text(&a);
    }
    over(&a);
    return s->rc;
}

void lite_finalize(LiteStmt *st) {
    if (!st) return;
    if (st->here) sqlite3_finalize(st->here);
    else {
        Buf b = ask(st->db->there, 'F');
        put_number(&b, st->number);
        tell(st->db->there, &b);
        for (uint32_t i = 0; i < st->params + st->columns * 4u; i++) free(st->names[i]);
        free(st->names);
        free(st->binds);
        free(st->row);
        free(st->ahead.data);
    }
    free(st);
}

void lite_reset(LiteStmt *st) {
    if (st->here) { sqlite3_reset(st->here); return; }
    Buf b = ask(st->db->there, 'R');
    put_number(&b, st->number);
    tell(st->db->there, &b);
    st->left = 0;
    st->then = 0;
}

static void put_cell(Buf *b, const LiteCell *c) {
    char kind = (char)(c->kind == SQLITE_NULL ? 0 : c->kind);
    put(b, &kind, 1);
    if (kind == SQLITE_INTEGER) put(b, &c->whole, 8);
    else if (kind == SQLITE_FLOAT) put(b, &c->real, 8);
    else if (kind) put_text(b, c->text, c->len);
}

int lite_step(LiteStmt *st, uint32_t ahead) {
    if (st->here) return sqlite3_step(st->here);
    Seat *s = st->db->there;
    if (!st->left) {
        // Everything after the last row was told together with it.
        if (st->then && st->then != SQLITE_ROW) return st->then;
        Buf b = ask(s, 'S');
        put_number(&b, st->number);
        put_number(&b, ahead ? ahead : 1);
        put(&b, st->bound ? "\1" : "\0", 1);
        if (st->bound) { put_number(&b, st->params); for (uint32_t i = 0; i < st->params; i++) put_cell(&b, &st->binds[i]); }
        st->bound = false;
        Answer a;
        s->saving = !st->reads && s->free;
        bool ok = call(s, &b, &a);
        s->saving = false;
        if (!ok) { st->then = 0; return s->rc; }
        st->left = take_number(&a);
        st->then = s->rc;
        st->ahead.len = st->at = 0;
        buf_add(&st->ahead, a.p, (size_t)(a.end - a.p));
        over(&a);
        if (!st->left) { int rc = st->then; if (rc != SQLITE_DONE && rc != SQLITE_ROW) st->then = 0; return rc; }
    }
    st->left--;
    Answer row = { NULL, st->ahead.data + st->at, st->ahead.data + st->ahead.len };
    for (uint32_t i = 0; i < st->columns; i++) {
        LiteCell *c = &st->row[i];
        uint8_t kind;
        take(&row, &kind, 1);
        *c = (LiteCell){ .kind = kind ? kind : SQLITE_NULL };
        if (kind == SQLITE_INTEGER) take(&row, &c->whole, 8);
        else if (kind == SQLITE_FLOAT) take(&row, &c->real, 8);
        else if (kind) {
            c->len = take_number(&row);
            if ((size_t)(row.end - row.p) < (size_t)c->len + 1) c->len = 0;
            c->text = row.p;
            row.p += (size_t)c->len + 1;
        }
    }
    st->at = (size_t)(row.p - st->ahead.data);
    return SQLITE_ROW;
}

bool lite_reads(const LiteStmt *st) { return st->here ? sqlite3_stmt_readonly(st->here) != 0 : st->reads; }
int lite_columns(const LiteStmt *st) { return st->here ? sqlite3_column_count(st->here) : (int)st->columns; }

static const char *named(const LiteStmt *st, uint32_t i) { return *st->names[i] ? st->names[i] : NULL; }

const char *lite_param(const LiteStmt *st, int i) {
    if (st->here) return sqlite3_bind_parameter_name(st->here, i);
    return i >= 1 && (uint32_t)i <= st->params ? named(st, (uint32_t)i - 1) : NULL;
}

const char *lite_about(const LiteStmt *st, int i, int what) {
    if (st->here) return what == LITE_NAME ? sqlite3_column_name(st->here, i) : what == LITE_TYPE ? sqlite3_column_decltype(st->here, i) : what == LITE_TABLE ? sqlite3_column_table_name(st->here, i) : sqlite3_column_origin_name(st->here, i);
    return named(st, st->params + (uint32_t)i * 4u + (uint32_t)what);
}

static void bind(LiteStmt *st, int at, LiteCell c) {
    st->bound = true;
    if (at >= 1 && (uint32_t)at <= st->params) st->binds[at - 1] = c;
}

void lite_bind_null(LiteStmt *st, int at) { if (st->here) sqlite3_bind_null(st->here, at); else bind(st, at, (LiteCell){ .kind = SQLITE_NULL }); }
void lite_bind_whole(LiteStmt *st, int at, int64_t v) { if (st->here) sqlite3_bind_int64(st->here, at, v); else bind(st, at, (LiteCell){ .kind = SQLITE_INTEGER, .whole = v }); }
void lite_bind_real(LiteStmt *st, int at, double v) { if (st->here) sqlite3_bind_double(st->here, at, v); else bind(st, at, (LiteCell){ .kind = SQLITE_FLOAT, .real = v }); }
void lite_bind_text(LiteStmt *st, int at, const char *p, uint64_t n) { if (st->here) sqlite3_bind_text64(st->here, at, p, n, SQLITE_STATIC, SQLITE_UTF8); else bind(st, at, (LiteCell){ .kind = SQLITE_TEXT, .text = p, .len = (uint32_t)n }); }
void lite_bind_blob(LiteStmt *st, int at, const char *p, uint64_t n) { if (st->here) sqlite3_bind_blob64(st->here, at, p, n, SQLITE_STATIC); else bind(st, at, (LiteCell){ .kind = SQLITE_BLOB, .text = p, .len = (uint32_t)n }); }

LiteCell lite_far_cell(LiteStmt *st, int i) {
    LiteCell c = st->row[i];
    if (c.kind == SQLITE_NULL) { c.text = NULL; c.len = 0; }
    if (c.kind == SQLITE_INTEGER) snprintf(st->said, sizeof st->said, "%lld", (long long)c.whole);
    else if (c.kind == SQLITE_FLOAT) sqlite3_snprintf(sizeof st->said, st->said, "%!.15g", c.real);
    else return c;
    c.text = st->said;
    c.len = (uint32_t)strlen(st->said);
    if (c.kind == SQLITE_FLOAT) c.whole = (int64_t)c.real;
    return c;
}

// ---- many rows, and whole files

uint32_t lite_together(Lite *db, const char *all, uint32_t count) {
    Seat *s = db->there;
    Buf b = ask(s, 'Q');
    put_number(&b, count);
    for (uint32_t i = 0; i < count; i++) { size_t n = strlen(all); put_text(&b, all, n); all += n + 1; }
    Answer a;
    // Outside of a transaction each of them is saved by itself.
    s->saving = s->free;
    bool ok = call(s, &b, &a);
    s->saving = false;
    if (!ok) return 0;
    uint32_t done = take_number(&a);
    over(&a);
    return done;
}

uint32_t lite_many(Lite *db, LiteStmt *stmt, LiteStmt *known, LiteStmt *change, const LiteCell *cells, const bool *keys, uint32_t wide, uint32_t rows, uint64_t *fresh) {
    Seat *s = db->there;
    Buf b = ask(s, 'M');
    put_number(&b, stmt ? stmt->number : 0);
    put_number(&b, known ? known->number : 0);
    put_number(&b, change ? change->number : 0);
    put_number(&b, wide);
    put_number(&b, rows);
    for (uint32_t i = 0; i < wide; i++) put(&b, keys[i] ? "\1" : "\0", 1);
    for (size_t i = 0; i < (size_t)wide * rows; i++) put_cell(&b, &cells[i]);
    Answer a;
    *fresh = 0;
    if (!call(s, &b, &a)) return 0;
    uint32_t done = take_number(&a);
    take(&a, fresh, 8);
    over(&a);
    return done;
}

static bool quit(Session *s, Lite *db, Result *r) {
    result_fail(r, lite_lost(db) ? BQL_LOST : ssh_leaving(s) ? BQL_CANCELLED : BQL_ERROR, db->there->error && *db->there->error ? db->there->error : "The other computer did not say why.");
    return false;
}

// Follows a copy on the other computer until it is done. `size` gets how long the file there is.
static bool follow(Session *s, Lite *db, Buf *b, uint64_t *size, char **path, Result *r) {
    Seat *seat = db->there;
    Answer a;
    if (!tell(seat, b)) { lost(seat); return quit(s, db, r); }
    for (;;) {
        if (!listen_to(seat, &a)) return quit(s, db, r);
        if (seat->rc != SQLITE_ROW) break;
        uint32_t done = take_number(&a), all = take_number(&a);
        // Thousandths, as nobody knows a page.
        s->seen_rows = all ? (uint64_t)done * 1000 / all : 0;
        over(&a);
    }
    bool ok = seat->rc == SQLITE_DONE || seat->rc == SQLITE_OK;
    if (ok && size) take(&a, size, 8);
    if (ok && path) *path = take_text(&a);
    over(&a);
    return ok || quit(s, db, r);
}

static void drop(Seat *s) { Buf b = ask(s, 'D'); tell(s, &b); }

static bool simple(Session *s, Lite *db, Buf *b, Result *r) {
    Answer a;
    if (!call(db->there, b, &a)) return quit(s, db, r);
    over(&a);
    return db->there->rc == SQLITE_OK || quit(s, db, r);
}

bool lite_fetch(Session *s, Lite *db, int fd, Result *r) {
    Seat *seat = db->there;
    uint64_t size = 0, at = 0;
    Buf b = ask(seat, 'B');
    if (!simple(s, db, &b, r)) return false;
    b = ask(seat, 'C');
    put(&b, "\0", 1);
    if (!follow(s, db, &b, &size, NULL, r)) return false;
    bool ok = true;
    while (ok && at < size) {
        if (ssh_leaving(s)) { result_fail(r, BQL_CANCELLED, "Stopped."); ok = false; break; }
        Answer a;
        b = ask(seat, 'G');
        put(&b, &at, 8);
        put_number(&b, 1u << 20);
        if (!call(seat, &b, &a) || seat->rc != SQLITE_OK) { ok = quit(s, db, r); break; }
        uint32_t n = take_number(&a);
        if (!n || (size_t)(a.end - a.p) < n) { result_fail(r, BQL_ERROR, "The copy on the other computer ended too early."); ok = false; }
        else if (!write_all(fd, a.p, n)) { result_fail(r, BQL_ERROR, strerror(errno)); ok = false; }
        over(&a);
        at += n;
        s->seen_bytes = at;
        s->seen_rows = at * 1000 / size;
    }
    if (!lite_lost(db)) drop(seat);
    return ok;
}

bool lite_send(Session *s, Lite *db, int fd, Result *r) {
    Seat *seat = db->there;
    Buf b = ask(seat, 'B');
    if (!simple(s, db, &b, r)) return false;
    off_t all = lseek(fd, 0, SEEK_END), at = 0;
    lseek(fd, 0, SEEK_SET);
    char *part = room(1u << 20);
    bool ok = true;
    while (ok) {
        if (ssh_leaving(s)) { result_fail(r, BQL_CANCELLED, "Stopped."); ok = false; break; }
        ssize_t n = read(fd, part, 1u << 20);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) { result_fail(r, BQL_ERROR, strerror(errno)); ok = false; }
        if (n <= 0) break;
        b = ask(seat, 'U');
        put_text(&b, part, (size_t)n);
        ok = simple(s, db, &b, r);
        at += n;
        s->seen_bytes = (uint64_t)at;
        s->seen_rows = all > 0 ? (uint64_t)(at * 1000 / all) : 0;
    }
    free(part);
    if (ok) {
        uint64_t size;
        b = ask(seat, 'C');
        put(&b, "\1", 1);
        ok = follow(s, db, &b, &size, NULL, r);
    }
    if (!lite_lost(db)) drop(seat);
    return ok;
}

char *lite_keep(Session *s, Lite *db, const char *path, Result *r) {
    char *kept = NULL;
    Buf b = ask(db->there, 'K');
    put_text(&b, path, strlen(path));
    return follow(s, db, &b, NULL, &kept, r) ? kept : NULL;
}

// Files are made and taken away without a database being open, so this takes a seat only for a moment.
static bool moment(Session *s, char op, const char *path, Result *r) {
    Far *f = far_open(s, r);
    if (!f) return false;
    Lite db = { .there = seat_open(f) };
    Buf b = ask(db.there, op);
    put_text(&b, path, strlen(path));
    bool ok = simple(s, &db, &b, r);
    b = ask(db.there, 'X');
    tell(db.there, &b);
    seat_close(db.there);
    return ok;
}

bool lite_make(Session *s, const char *path, Result *r) {
    if (moment(s, 'N', path, r)) return true;
    if (r->error && strstr(r->error, "File exists")) {
        char why[1200];
        snprintf(why, sizeof why, "There is a file called %.1000s already.", path);
        result_fail(r, BQL_ERROR, why);
    }
    return false;
}

void lite_unmake(Session *s, const char *path) {
    Result *none = result_new();
    moment(s, 'Z', path, none);
    result_drop(none);
}
