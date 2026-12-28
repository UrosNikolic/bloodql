#include "cross.h"
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// At most one for every session, and there are fewer of those.
enum { MOST = 64 };

typedef struct {
    uint64_t id;
    // Both ends of a pipe, or one file without a name that is written first and then read as often as needed.
    int in, out;
    bool twice, wrote, done;
    char why[500];
    char *told;
} Cross;

static Cross all[MOST];
static uint64_t last;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t ready = PTHREAD_COND_INITIALIZER;

bool is_cross(const char *path) { return path && !strncmp(path, "cross:", 6); }

static Cross *found(const char *path) {
    if (!is_cross(path)) return NULL;
    uint64_t id = strtoull(path + 6, NULL, 10);
    for (int i = 0; id && i < MOST; i++) if (all[i].id == id) return &all[i];
    return NULL;
}

// Both sides are through with it.
static void leave(Cross *c) {
    if (!c->wrote || !c->done) return;
    if (c->in >= 0) close(c->in);
    if (c->out >= 0) close(c->out);
    free(c->told);
    *c = (Cross){ .in = -1, .out = -1 };
}

// Makes a new one and returns its number, or zero. With `twice` the rows can be read more than once, which needs
// room on the disk in `folder`. The file has no name there, so it is gone whatever happens to the program.
uint64_t bql_cross(uint32_t twice, const uint8_t *folder, size_t folder_len) {
    // Writing to a side that nobody reads any more is an answer and no reason to end.
    signal(SIGPIPE, SIG_IGN);
    int ends[2] = { -1, -1 };
    if (twice) {
        char path[4200];
        if (folder_len > 4000) return 0;
        snprintf(path, sizeof path, "%.*s/crossing-XXXXXX", (int)folder_len, (const char *)folder);
        ends[1] = mkstemp(path);
        if (ends[1] < 0) return 0;
        unlink(path);
        fcntl(ends[1], F_SETFD, FD_CLOEXEC);
    } else {
        if (pipe(ends) != 0) return 0;
        for (int i = 0; i < 2; i++) fcntl(ends[i], F_SETFD, FD_CLOEXEC);
#ifdef F_SETPIPE_SZ
        fcntl(ends[1], F_SETPIPE_SZ, 1 << 20);
#endif
    }
    uint64_t id = 0;
    pthread_mutex_lock(&lock);
    for (int i = 0; i < MOST && !id; i++) if (!all[i].id) { all[i] = (Cross){ .id = id = ++last, .in = ends[0], .out = ends[1], .twice = twice != 0 }; }
    pthread_mutex_unlock(&lock);
    if (!id) for (int i = 0; i < 2; i++) if (ends[i] >= 0) close(ends[i]);
    return id;
}

void cross_tell(const char *path, char *text) {
    pthread_mutex_lock(&lock);
    Cross *c = found(path);
    if (c && !c->told) { c->told = text; text = NULL; }
    pthread_mutex_unlock(&lock);
    free(text);
}

char *cross_told(const char *path) {
    pthread_mutex_lock(&lock);
    Cross *c = found(path);
    char *text = c && c->told ? strdup(c->told) : NULL;
    pthread_mutex_unlock(&lock);
    return text;
}

int cross_write(const char *path) {
    pthread_mutex_lock(&lock);
    Cross *c = found(path);
    int fd = c && !c->wrote ? c->out : -1;
    pthread_mutex_unlock(&lock);
    if (fd < 0) errno = EPIPE;
    return fd;
}

void cross_wrote(const char *path, const char *why) {
    pthread_mutex_lock(&lock);
    Cross *c = found(path);
    if (c && !c->wrote) {
        c->wrote = true;
        if (why) snprintf(c->why, sizeof c->why, "%s", *why ? why : "The rows could not be read.");
        // Whoever reads sees the end only now, when it is known whether everything is there.
        if (!c->twice) { close(c->out); c->out = -1; }
        pthread_cond_broadcast(&ready);
        leave(c);
    }
    pthread_mutex_unlock(&lock);
}

int cross_read(const char *path) {
    pthread_mutex_lock(&lock);
    Cross *c = found(path);
    int fd = -1;
    if (c && c->twice) {
        while (!c->wrote) pthread_cond_wait(&ready, &lock);
        fd = dup(c->out);
        if (fd >= 0) { fcntl(fd, F_SETFD, FD_CLOEXEC); lseek(fd, 0, SEEK_SET); }
    } else if (c) { fd = c->in; c->in = -1; }
    pthread_mutex_unlock(&lock);
    if (fd < 0) errno = EPIPE;
    return fd;
}

bool cross_whole(const char *path, char *why, size_t room) {
    pthread_mutex_lock(&lock);
    Cross *c = found(path);
    bool whole = c && c->wrote && !*c->why;
    if (!whole) snprintf(why, room, "%s", c && *c->why ? c->why : "The rows did not all arrive.");
    pthread_mutex_unlock(&lock);
    return whole;
}

void cross_done(const char *path) {
    pthread_mutex_lock(&lock);
    Cross *c = found(path);
    if (c && !c->done) {
        c->done = true;
        if (c->in >= 0) { close(c->in); c->in = -1; }
        leave(c);
    }
    pthread_mutex_unlock(&lock);
}

// Ends both sides, for a copy that could not even be started.
void bql_cross_drop(uint64_t id) {
    char path[40];
    snprintf(path, sizeof path, "cross:%llu", (unsigned long long)id);
    cross_wrote(path, "This was not started.");
    cross_done(path);
}
