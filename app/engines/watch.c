// Tells the window when files in a folder change, so nothing has to look again and again.
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <time.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#include <sys/event.h>
#include <sys/time.h>
#else
#include <dirent.h>
#include <errno.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <sys/timerfd.h>
#endif

static int watching = -1;

#ifndef __APPLE__
// Linux gives every person a limited number of watchers, and other programs can have all of them. A clock takes the place
// of ours then, and with each second the folders are compared with what was there before.
static char *folders[16];
static size_t folder_count;
static bool by_clock;
static uint64_t before;

static void mix(uint64_t *sum, const void *what, size_t n) { for (size_t i = 0; i < n; i++) *sum = (*sum ^ ((const uint8_t *)what)[i]) * 1099511628211u; }

static uint64_t folders_now(void) {
    uint64_t all = 0;
    for (size_t i = 0; i < folder_count; i++) {
        DIR *d = opendir(folders[i]);
        if (!d) continue;
        for (struct dirent *one; (one = readdir(d));) {
            struct stat s;
            if (one->d_name[0] == '.' || fstatat(dirfd(d), one->d_name, &s, 0) != 0 || S_ISDIR(s.st_mode)) continue;
            // Added up, since the files can come in any order.
            uint64_t sum = 14695981039346656037u + i;
            mix(&sum, one->d_name, strlen(one->d_name));
            mix(&sum, &s.st_mtim, sizeof s.st_mtim);
            mix(&sum, &s.st_ino, sizeof s.st_ino);
            mix(&sum, &s.st_size, sizeof s.st_size);
            all += sum;
        }
        closedir(d);
    }
    return all;
}

// The window may wait on the old file already, so the clock takes its number.
static void use_clock(void) {
    int clock = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    if (clock < 0) return;
    struct itimerspec each = { .it_interval.tv_sec = 1, .it_value.tv_sec = 1 };
    timerfd_settime(clock, 0, &each, NULL);
    if (watching < 0) watching = clock;
    else { dup3(clock, watching, O_CLOEXEC); close(clock); }
    by_clock = true;
}
#endif

// Adds a folder. Returns something the window can wait on, the same one every time.
int32_t bql_watch(const uint8_t *path, size_t len) {
    char *name = malloc(len + 1);
    if (!name) return -1;
    memcpy(name, path, len);
    name[len] = 0;
#ifdef __APPLE__
    if (watching < 0) {
        watching = kqueue();
        if (watching >= 0) fcntl(watching, F_SETFD, FD_CLOEXEC);
    }
    int folder = open(name, O_EVTONLY | O_CLOEXEC);
    if (watching >= 0 && folder >= 0) {
        struct kevent e;
        EV_SET(&e, folder, EVFILT_VNODE, EV_ADD | EV_CLEAR, NOTE_WRITE | NOTE_EXTEND, 0, NULL);
        kevent(watching, &e, 1, NULL, 0, NULL);
    }
#else
    if (watching < 0) watching = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    bool none = watching < 0 || (!by_clock && inotify_add_watch(watching, name, IN_CLOSE_WRITE | IN_MOVED_TO | IN_DELETE | IN_MOVED_FROM) < 0 && (errno == ENOSPC || errno == ENOMEM));
    if (folder_count < sizeof folders / sizeof *folders) folders[folder_count++] = strdup(name);
    if (none) use_clock();
    if (by_clock) before = folders_now();
#endif
    free(name);
    return watching;
}

// Forgets what was reported so far. Returns 1 if anything changed.
uint32_t bql_watched(void) {
    uint32_t any = 0;
    if (watching < 0) return 0;
#ifdef __APPLE__
    struct kevent e[16];
    struct timespec now = { 0, 0 };
    while (kevent(watching, NULL, 0, e, 16, &now) > 0) any = 1;
#else
    char events[4096] __attribute__((aligned(8)));
    while (read(watching, events, sizeof events) > 0) any = 1;
    if (by_clock) {
        uint64_t now = folders_now();
        any = now != before;
        before = now;
    }
#endif
    return any;
}

// Holds a lock for as long as this program runs, or asks whether another program holds it. The system
// lets go of it even after a crash. With 2 only one program can hold it.
uint32_t bql_present(const uint8_t *path, size_t len, uint32_t hold) {
    char *name = malloc(len + 1);
    if (!name) return 0;
    memcpy(name, path, len);
    name[len] = 0;
    int file = open(name, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    free(name);
    if (file < 0) return 0;
    if (hold == 2 && flock(file, LOCK_EX | LOCK_NB) != 0) { close(file); return 0; }
    if (hold == 2) return 1;
    if (hold) return flock(file, LOCK_SH | LOCK_NB) == 0;
    uint32_t held = flock(file, LOCK_EX | LOCK_NB) != 0;
    close(file);
    return held;
}

// Files on their way to the disk. A rename alone may reach it before what is in the file does.
static pthread_mutex_t settling_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t settling_none = PTHREAD_COND_INITIALIZER;
static int settling;

static void *settle_one(void *arg) {
    int file = open(arg, O_RDONLY | O_CLOEXEC);
    if (file >= 0) { fsync(file); close(file); }
    free(arg);
    pthread_mutex_lock(&settling_lock);
    if (--settling == 0) pthread_cond_broadcast(&settling_none);
    pthread_mutex_unlock(&settling_lock);
    return NULL;
}

void bql_settle(const uint8_t *path, size_t len) {
    char *name = malloc(len + 1);
    if (!name) return;
    memcpy(name, path, len);
    name[len] = 0;
    pthread_mutex_lock(&settling_lock);
    // On a disk that hangs they would only pile up, and the system writes them by itself in the end.
    bool go = settling < 16;
    if (go) settling++;
    pthread_mutex_unlock(&settling_lock);
    pthread_t one;
    if (go && pthread_create(&one, NULL, settle_one, name) == 0) { pthread_detach(one); return; }
    free(name);
    if (!go) return;
    pthread_mutex_lock(&settling_lock);
    settling--;
    pthread_mutex_unlock(&settling_lock);
}

// Before the program ends, but never longer than somebody would notice.
void bql_settled(uint32_t ms) {
    struct timespec until;
    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_sec += ms / 1000;
    until.tv_nsec += (long)(ms % 1000) * 1000000;
    if (until.tv_nsec >= 1000000000) { until.tv_nsec -= 1000000000; until.tv_sec++; }
    pthread_mutex_lock(&settling_lock);
    while (settling > 0 && pthread_cond_timedwait(&settling_none, &settling_lock, &until) == 0) {}
    pthread_mutex_unlock(&settling_lock);
}

// Whether the program that started this one has gone away and will not read an answer.
uint32_t bql_alone(void) {
    struct pollfd in = { .fd = 0, .events = 0 };
    return poll(&in, 1, 0) > 0 && (in.revents & (POLLHUP | POLLERR | POLLNVAL));
}

// Where this program is.
int64_t bql_program(uint8_t *out, size_t cap) {
    char path[4096];
#ifdef __APPLE__
    uint32_t size = sizeof path;
    if (_NSGetExecutablePath(path, &size) != 0) return -1;
    char *real = realpath(path, NULL);
#else
    char *real = realpath("/proc/self/exe", path) ? strdup(path) : NULL;
#endif
    if (!real) return -1;
    size_t n = strlen(real);
    if (n <= cap) memcpy(out, real, n);
    free(real);
    return n <= cap ? (int64_t)n : -1;
}
