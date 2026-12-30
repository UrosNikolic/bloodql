// Brings newer versions of this app. What is new is signed, and every file is checked against that before anything of it
// is used. The new version is made ready beside the old one, and both change places in one step, so there is always a whole
// app where the app is. It also brings the engines that only some people need, such as the one for DuckDB files.
#include "duck.h"
#include "process.h"
#include "web.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <openssl/evp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

enum { MOST_NEWS = 64 << 10, SIGNATURE = 64, PATH_ROOM = 4096 };
static const uint64_t MOST_FILE = 512ull << 20;

typedef struct { Web *web; } Renew;

static bool renew_open(Session *s, Result *r) {
    (void)r;
    s->conn = calloc(1, sizeof(Renew));
    if (!s->conn) abort();
    return true;
}
static void renew_close(Session *s) {
    free(s->conn);
    s->conn = NULL;
}
static void show(Session *s, Web *web) {
    pthread_mutex_lock(&s->lock);
    ((Renew *)s->conn)->web = web;
    pthread_mutex_unlock(&s->lock);
}
static void renew_cancel(Session *s) {
    pthread_mutex_lock(&s->lock);
    Renew *m = s->conn;
    if (m && m->web) wire_stop(&m->web->wire);
    pthread_mutex_unlock(&s->lock);
}
static bool stopped(Session *s) {
    pthread_mutex_lock(&s->lock);
    bool yes = s->cancelled || s->closing;
    pthread_mutex_unlock(&s->lock);
    return yes;
}

static void answer(Result *r, const char *text, size_t len) {
    result_columns(r, 1);
    r->names[0] = copy_text("said");
    r->types[0] = copy_text("text");
    result_value(r, text, len, false);
}

static bool from_hex(const char *hex, uint8_t *out, size_t n) {
    if (strlen(hex) != n * 2) return false;
    for (size_t i = 0; i < n; i++) {
        unsigned byte;
        if (strspn(hex + i * 2, "0123456789abcdef") < 2 || sscanf(hex + i * 2, "%2x", &byte) != 1) return false;
        out[i] = (uint8_t)byte;
    }
    return true;
}

// Whether the owner of this key wrote exactly these bytes.
static bool signed_by(const char *key_hex, const char *signature_hex, const char *data, size_t len) {
    uint8_t key[32], signature[SIGNATURE];
    if (!from_hex(key_hex, key, sizeof key) || !from_hex(signature_hex, signature, sizeof signature)) return false;
    EVP_PKEY *pkey = EVP_PKEY_new_raw_public_key(EVP_PKEY_ED25519, NULL, key, sizeof key);
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    bool good = pkey && ctx && EVP_DigestVerifyInit(ctx, NULL, NULL, NULL, pkey) == 1 && EVP_DigestVerify(ctx, signature, sizeof signature, (const uint8_t *)data, len) == 1;
    EVP_MD_CTX_free(ctx);
    EVP_PKEY_free(pkey);
    return good;
}

static void hang_up(Session *s, Web *web) {
    show(s, NULL);
    wire_close(&web->wire);
}

typedef struct { char *text; size_t room; } Moved;
static void hear_moved(void *hears, const char *name, const char *value) {
    Moved *m = hears;
    if (strcasecmp(name, "location") == 0) snprintf(m->text, m->room, "%s", value);
}

// Asks for an address. Only encrypted, except on this computer itself, which is how the tests do it.
// `moved` is how often the server may send it on to another address, which only a file with a known checksum does.
static bool ask(Session *s, Web *web, const char *url, const char *more, int moved, Result *r) {
    Address a;
    char why[320], next[PATH_ROOM], there[PATH_ROOM + 300];
    if (!web_address(url, &a) || (!a.tls && !web_here(a.host))) { result_fail(r, BQL_ERROR, "The address of the server could not be read."); return false; }
    if (!web_reach(&web->wire, s, a.host, a.port, a.tls, r)) return false;
    show(s, web);
    wire_patience(&web->wire, 30);
    Moved to = { next, sizeof next };
    next[0] = 0;
    if (moved) { web->heard = hear_moved; web->hears = &to; }
    bool heard = !stopped(s) && web_ask(web, &a, more, NULL);
    if (heard && moved && web->code >= 301 && web->code <= 308 && next[0]) {
        hang_up(s, web);
        memset(web, 0, sizeof *web);
        if (a.tls && next[0] != '/' && strncmp(next, "https://", 8) != 0) { result_fail(r, BQL_ERROR, "The server sent this on to an address without encryption."); return false; }
        // A path alone is on the same server.
        if (next[0] == '/') snprintf(there, sizeof there, "%s://%s:%s%s", a.tls ? "https" : "http", a.host, a.port, next);
        else snprintf(there, sizeof there, "%s", next);
        return ask(s, web, there, more, moved - 1, r);
    }
    if (!heard || web->code != 200) {
        if (web->code) snprintf(why, sizeof why, "%s answered with %d.", a.host, web->code);
        else snprintf(why, sizeof why, "%s did not answer.", a.host);
        show(s, NULL);
        wire_close(&web->wire);
        result_fail(r, BQL_LOST, why);
        return false;
    }
    return true;
}

// The values are the public key, and a header that says which version asks. The answer is the signature on one line and
// what is new after it. Nothing is passed on that was not signed.
static void look(Session *s, const Statement *st, Result *r) {
    Web web = { 0 };
    if (!ask(s, &web, st->sql, st->values[2], 0, r)) return;
    Buf all = { 0 };
    char some[4096];
    size_t n;
    while (all.len <= MOST_NEWS && (n = web_some(&web, some, sizeof some)) > 0) web_push(&all, some, n);
    hang_up(s, &web);
    char *end = all.len && all.len <= MOST_NEWS ? memchr(all.data, '\n', all.len) : NULL;
    bool good = false;
    if (end) {
        *end = 0;
        size_t rest = all.len - (size_t)(end + 1 - all.data);
        good = signed_by(st->values[1], all.data, end + 1, rest);
        if (good) answer(r, end + 1, rest);
    }
    if (!good) result_fail(r, BQL_ERROR, "What the server says about updates is not signed by BloodQL, so it was left alone.");
    free(all.data);
}

static int drop_one(const char *path, const struct stat *st, int what, struct FTW *at) {
    (void)st; (void)what; (void)at;
    return remove(path);
}
static void drop(const char *path) { nftw(path, drop_one, 16, FTW_DEPTH | FTW_PHYS); }

// The places beside the app. `name` is `new` for the one that waits, `old` for the one before this, and `part` for one that is being fetched.
static bool beside(const char *home, const char *name, const char *inside, char *out) {
    const char *slash = strrchr(home, '/');
    if (!slash || slash == home || !slash[1]) return false;
    int n = snprintf(out, PATH_ROOM, "%.*s/.%s.%s%s", (int)(slash - home), home, slash + 1, name, inside);
    return n > 0 && n < PATH_ROOM;
}

static bool write_text(const char *path, const char *text) {
    FILE *f = fopen(path, "w");
    if (!f) return false;
    bool good = fputs(text, f) >= 0;
    return fclose(f) == 0 && good;
}
static void read_text(const char *path, char *out, size_t room) {
    size_t n = 0;
    FILE *f = fopen(path, "r");
    if (f) { n = fread(out, 1, room - 1, f); fclose(f); }
    while (n && out[n - 1] <= ' ') n--;
    out[n] = 0;
}

#ifdef __APPLE__
static const char *const PROGRAM = "/Contents/MacOS/start";
static const char *const INSIDE = "BloodQL.app";
#else
static const char *const PROGRAM = "/bloodql";
static const char *const INSIDE = "BloodQL";
#endif

// Only one window at a time works on this. The lock goes away with the file.
static int hold(const char *home) {
    char path[PATH_ROOM];
    if (!beside(home, "lock", "", path)) return -1;
    int fd = open(path, O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (fd >= 0 && flock(fd, LOCK_EX | LOCK_NB) != 0) { close(fd); fd = -1; }
    return fd;
}

// 0 when the app here can change itself, 1 when it is not one of our packages, 2 when this user may not write there,
// 3 when something of somebody else is in its folder, 4 when it is a file that people fetch and install themselves, and 5
// when a package manager brings new versions.
uint32_t bql_renews(const uint8_t *text, uint64_t len) {
    char home[PATH_ROOM], path[PATH_ROOM + 32];
    if (len == 0 || len >= sizeof home) return 1;
    memcpy(home, text, len);
    home[len] = 0;
#ifdef __APPLE__
    snprintf(path, sizeof path, "%s/Contents/Resources/package.txt", home);
#else
    snprintf(path, sizeof path, "%s/package.txt", home);
#endif
    char kind[64];
    read_text(path, kind, sizeof kind);
    if (strcmp(kind, "file") == 0 || strcmp(kind, "appimage") == 0) return 4;
    if (strcmp(kind, "manager") == 0) return 5;
    if (strcmp(kind, "folder") != 0) return 1;
    char *slash = strrchr(home, '/');
    if (!slash || slash == home) return 1;
    *slash = 0;
    bool may = access(home, W_OK) == 0;
    *slash = '/';
    if (!may || access(home, W_OK) != 0) return 2;
#ifndef __APPLE__
    static const char *const ours[] = { ".", "..", "bloodql", "lib", "assets", "package.txt", "licences", "install", NULL };
    DIR *d = opendir(home);
    if (!d) return 2;
    bool strange = false;
    for (struct dirent *e; (e = readdir(d));) {
        bool known = false;
        for (int i = 0; ours[i]; i++) if (strcmp(e->d_name, ours[i]) == 0) known = true;
        if (!known) strange = true;
    }
    closedir(d);
    if (strange) return 3;
#endif
    return 0;
}

// Writes what lies at an address into a new file. It has to be exactly this long and have this checksum.
// The session hears how much is there. A failure says why, or `spoiled` when something else arrived.
static bool bring(Session *s, const char *url, int moved, uint64_t size, const uint8_t *want, const char *file, const char *no_room, const char *spoiled, Result *r) {
    Web web = { 0 };
    uint64_t got = 0;
    uint8_t have[32];
    char some[16384];
    size_t n;
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    if (!ctx) abort();
    FILE *out = fopen(file, "wbx");
    bool good = out && EVP_DigestInit_ex(ctx, EVP_sha256(), NULL) == 1, asked = false;
    if (!good) result_fail(r, BQL_ERROR, no_room);
    else good = asked = ask(s, &web, url, "", moved, r);
    if (asked) {
        while (good && got <= size && (n = web_some(&web, some, sizeof some)) > 0) {
            got += n;
            good = got <= size && fwrite(some, 1, n, out) == n && EVP_DigestUpdate(ctx, some, n) == 1 && !stopped(s);
            s->seen_bytes = got;
        }
        hang_up(s, &web);
    }
    if (out) good = fclose(out) == 0 && good;
    if (asked && (!good || got != size || EVP_DigestFinal_ex(ctx, have, NULL) != 1 || memcmp(want, have, sizeof have) != 0)) {
        good = false;
        result_fail(r, BQL_LOST, spoiled);
    }
    EVP_MD_CTX_free(ctx);
    return good;
}

// Everything in this folder is on the disk after this, also when the computer loses power.
static void settle(const char *path) {
#ifdef __APPLE__
    (void)path;
    sync();
#else
    int folder = open(path, O_RDONLY | O_CLOEXEC);
    if (folder >= 0) { syncfs(folder); close(folder); }
#endif
}

// The values are the size, the checksum, the folder of the app, the version that comes and the one that is here now.
static void fetch(Session *s, const Statement *st, Result *r) {
    uint64_t size = strtoull(st->values[1], NULL, 10);
    const char *sum = st->values[2], *home = st->values[3], *version = st->values[4], *now = st->values[5];
    char part[PATH_ROOM], file[PATH_ROOM], fresh[PATH_ROOM], ready[PATH_ROOM], path[PATH_ROOM + 64];
    uint8_t want[32];
    if (size == 0 || size > MOST_FILE || !from_hex(sum, want, sizeof want) || !beside(home, "part", "", part) || !beside(home, "part", "/file", file) || !beside(home, "part", "/app", fresh) || !beside(home, "new", "", ready)) {
        result_fail(r, BQL_ERROR, "The update could not be read.");
        return;
    }
    int lock = hold(home);
    if (lock < 0) { result_fail(r, BQL_ERROR, "Another window is getting the update."); return; }
    drop(part);
    static const char no_room[] = "There is no room to write the update.";
    bool good = mkdir(part, 0700) == 0;
    if (!good) { result_fail(r, BQL_ERROR, no_room); goto done; }
    good = bring(s, st->sql, 0, size, want, file, no_room, "The update did not arrive whole, so it was thrown away.", r);
    if (!good) goto done;
    good = mkdir(fresh, 0700) == 0;
    if (good) {
#ifdef __APPLE__
        const char *unpack[] = { "/usr/bin/ditto", "-x", "-k", file, fresh, NULL };
#else
        const char *unpack[] = { "tar", "-xzf", file, "-C", fresh, "--no-same-owner", NULL };
#endif
        good = run_program(unpack, NULL, NULL) == 0;
    }
    remove(file);
#ifdef __APPLE__
    // The copy for early versions has a name of its own in its bundle, which the archive does not.
    const char *name = strrchr(home, '/');
    if (good && name && strcmp(name + 1, "BloodQL Preview.app") == 0) {
        snprintf(path, sizeof path, "%s/%s/Contents/Resources/preview", fresh, INSIDE);
        const char *dress[] = { path, NULL };
        good = run_program(dress, NULL, NULL) == 0;
    }
#endif
    // It has to start here and say which version it is. A computer that is too old for it keeps the version it has.
    snprintf(path, sizeof path, "%s/%s%s", fresh, INSIDE, PROGRAM);
    const char *start[] = { path, "--version", NULL };
    char *said = NULL;
    if (good) {
        good = run_program(start, NULL, &said) == 0 && said && strncmp(said, "BloodQL ", 8) == 0 && strncmp(said + 8, version, strlen(version)) == 0 && said[8 + strlen(version)] == '\n';
        free(said);
    }
    if (!good) { result_fail(r, BQL_ERROR, "The new version does not run on this computer, so this one stays."); goto done; }
    snprintf(path, sizeof path, "%s/for", part);
    good = write_text(path, now);
    snprintf(path, sizeof path, "%s/version", part);
    good = good && write_text(path, version);
    // A computer that loses power now must not find half an app later.
    settle(part);
    if (good) { drop(ready); good = rename(part, ready) == 0; }
    if (!good) result_fail(r, BQL_ERROR, no_room);
    else answer(r, version, strlen(version));
done:
    if (!good) drop(part);
    close(lock);
}

// Makes a folder and every one above it that is missing.
static bool make_folder(const char *path) {
    char all[PATH_ROOM];
    if (snprintf(all, sizeof all, "%s", path) >= (int)sizeof all) return false;
    for (char *p = all + 1; *p; p++) {
        if (*p != '/') continue;
        *p = 0;
        if (mkdir(all, 0700) != 0 && errno != EEXIST) return false;
        *p = '/';
    }
    return mkdir(all, 0700) == 0 || errno == EEXIST;
}

// Brings an engine. The values are the size, the checksum, the folder it goes into and the name of its one file in the archive.
// Everything happens beside that folder, which only appears once the engine is whole and runs here.
static void engine(Session *s, const Statement *st, Result *r) {
    uint64_t size = strtoull(st->values[1], NULL, 10);
    const char *folder = st->values[3], *name = st->values[4], *slash = strrchr(folder, '/');
    char above[PATH_ROOM], hold_at[PATH_ROOM], part[PATH_ROOM], file[PATH_ROOM + 64], there[PATH_ROOM + 64];
    uint8_t want[32];
    static const char no_room[] = "There is no room to write the DuckDB engine.";
    if (size == 0 || size > MOST_FILE || !from_hex(st->values[2], want, sizeof want) || folder[0] != '/' || !slash || slash == folder || strlen(folder) + 8 >= PATH_ROOM || !*name || strlen(name) > 48 || strchr(name, '/')) {
        result_fail(r, BQL_ERROR, "The DuckDB engine could not be read.");
        return;
    }
    snprintf(above, sizeof above, "%.*s", (int)(slash - folder), folder);
    snprintf(hold_at, sizeof hold_at, "%s.lock", folder);
    snprintf(part, sizeof part, "%s.part", folder);
    snprintf(file, sizeof file, "%s/file", part);
    snprintf(there, sizeof there, "%s/%s", folder, name);
    if (!make_folder(above)) { result_fail(r, BQL_ERROR, no_room); return; }
    int lock = open(hold_at, O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (lock < 0) { result_fail(r, BQL_ERROR, no_room); return; }
    // Another window may be at it, and what it brings is good for this one as well.
    while (flock(lock, LOCK_EX | LOCK_NB) != 0) {
        if (stopped(s)) { close(lock); result_fail(r, BQL_CANCELLED, "Stopped."); return; }
        usleep(100000);
    }
    s->seen_bytes = 0;
    drop(part);
    bool good = access(there, R_OK) == 0;
    if (!good) {
        good = mkdir(part, 0700) == 0;
        if (!good) result_fail(r, BQL_ERROR, no_room);
        good = good && bring(s, st->sql, 5, size, want, file, no_room, "The DuckDB engine did not arrive whole, so it was thrown away.", r);
        if (good) {
            const char *unpack[] = { "tar", "-xzf", file, "-C", part, name, NULL };
            good = run_program(unpack, NULL, NULL) == 0 && remove(file) == 0;
            settle(part);
            if (good) { drop(folder); good = rename(part, folder) == 0; }
            if (!good) result_fail(r, BQL_ERROR, no_room);
        }
        if (!good) drop(part);
    }
    if (good) {
        Result tried = { 0 };
        bql_duck_home((const uint8_t *)folder, strlen(folder));
        good = duck_library(&tried);
        result_forget(&tried);
        if (good) answer(r, "ready", 5);
        else { drop(folder); result_fail(r, BQL_ERROR, "The DuckDB engine does not run on this computer."); }
    }
    if (!good && stopped(s)) result_fail(r, BQL_CANCELLED, "Stopped.");
    close(lock);
}

static void renew_run(Session *s, Request *q, Result *r) {
    const Statement *st = &q->list[0];
    if (st->params == 3 && strcmp(st->values[0], "look") == 0) look(s, st, r);
    else if (st->params == 6 && strcmp(st->values[0], "fetch") == 0) fetch(s, st, r);
    else if (st->params == 5 && strcmp(st->values[0], "engine") == 0) engine(s, st, r);
    else result_fail(r, BQL_ERROR, "The update could not be read.");
}

static bool exchange(const char *a, const char *b, const char *spare) {
#ifdef __APPLE__
    if (renamex_np(a, b, RENAME_SWAP) == 0) return true;
#else
    if (renameat2(AT_FDCWD, a, AT_FDCWD, b, RENAME_EXCHANGE) == 0) return true;
#endif
    // Some file systems cannot do it in one step.
    if (rename(a, spare) != 0) return false;
    if (rename(b, a) == 0) return rename(spare, b) == 0;
    rename(spare, a);
    return false;
}

// Puts the version that waits in the place of this one, or with `back` the one before it. True when they changed places.
uint32_t bql_renew(const uint8_t *text, uint64_t len, const uint8_t *now_text, uint64_t now_len, uint32_t back) {
    char home[PATH_ROOM], from[PATH_ROOM], old[PATH_ROOM], app[PATH_ROOM], path[PATH_ROOM + 64], spare[PATH_ROOM + 64], now[64], is_for[64], version[64];
    if (len == 0 || len >= sizeof home || now_len >= sizeof now) return 0;
    memcpy(home, text, len);
    home[len] = 0;
    memcpy(now, now_text, now_len);
    now[now_len] = 0;
    snprintf(path, sizeof path, "/app/%s", INSIDE);
    if (!beside(home, back ? "old" : "new", "", from) || !beside(home, back ? "old" : "new", path, app) || !beside(home, "old", "", old)) return 0;
    if (access(app, F_OK) != 0) return 0;
    int lock = hold(home);
    if (lock < 0) return 0;
    snprintf(path, sizeof path, "%s/for", from);
    read_text(path, is_for, sizeof is_for);
    snprintf(path, sizeof path, "%s/version", from);
    read_text(path, version, sizeof version);
    // Somebody put another version here by hand since then, so what waits is out of date.
    bool good = strcmp(is_for, now) == 0;
    if (!good && !back) drop(from);
    snprintf(spare, sizeof spare, "%s/spare", from);
    good = good && exchange(home, app, spare);
    if (good) {
        // What lies there now is the version that was here.
        snprintf(path, sizeof path, "%s/for", from);
        write_text(path, version);
        snprintf(path, sizeof path, "%s/version", from);
        write_text(path, now);
        if (!back) { drop(old); rename(from, old); }
    }
    close(lock);
    return good;
}

// Which version waits, or with `back` which one can come back. Empty when there is none for the version that runs.
int64_t bql_waits(const uint8_t *text, uint64_t len, const uint8_t *now_text, uint64_t now_len, uint32_t back, uint8_t *out, uint64_t cap) {
    char home[PATH_ROOM], path[PATH_ROOM], is_for[64], version[64];
    if (len == 0 || len >= sizeof home) return 0;
    memcpy(home, text, len);
    home[len] = 0;
    if (!beside(home, back ? "old" : "new", "/for", path)) return 0;
    read_text(path, is_for, sizeof is_for);
    if (strlen(is_for) != now_len || memcmp(is_for, now_text, now_len) != 0) return 0;
    if (!beside(home, back ? "old" : "new", "/version", path)) return 0;
    read_text(path, version, sizeof version);
    size_t n = strlen(version);
    if (n <= cap) memcpy(out, version, n);
    return (int64_t)n;
}

// Starts the app that is in this place now, instead of this one. It only returns when that did not work.
void bql_again(const uint8_t *text, uint64_t len, const uint8_t *word, uint64_t word_len) {
    char home[PATH_ROOM], path[PATH_ROOM + 64], how[64];
    if (len == 0 || len >= sizeof home || word_len >= sizeof how) return;
    memcpy(home, text, len);
    home[len] = 0;
    memcpy(how, word, word_len);
    how[word_len] = 0;
#ifdef __APPLE__
    (void)path;
    // A Mac starts it with a clean environment, so what this app was started with goes along by name.
    static const char *const names[] = { "BLOODQL_HOME", "BLOODQL_UPDATES", "BLOODQL_UPDATES_KEY" };
    char set[3][PATH_ROOM + 64];
    const char *args[16] = { "/usr/bin/open", "-n" };
    int n = 2;
    for (int i = 0; i < 3; i++) {
        const char *is = getenv(names[i]);
        if (!is || strlen(is) >= PATH_ROOM) continue;
        snprintf(set[i], sizeof set[i], "%s=%s", names[i], is);
        args[n++] = "--env";
        args[n++] = set[i];
    }
    args[n++] = home;
    if (how[0]) { args[n++] = "--args"; args[n++] = how; }
    if (run_program(args, NULL, NULL) == 0) _exit(0);
#else
    snprintf(path, sizeof path, "%s%s", home, PROGRAM);
    // Files and connections of this run do not go along.
    for (int fd = 3; fd < 4096; fd++) fcntl(fd, F_SETFD, FD_CLOEXEC);
    char *args[] = { path, how[0] ? how : NULL, NULL };
    execv(path, args);
#endif
}

const Engine renew_engine = { renew_open, renew_run, renew_close, renew_cancel, .loader = NULL };
