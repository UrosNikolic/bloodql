// Tells the window when files in a folder change, so nothing has to look again and again.
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#include <sys/event.h>
#include <sys/time.h>
#else
#include <sys/inotify.h>
#endif

static int watching = -1;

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
    if (watching >= 0) inotify_add_watch(watching, name, IN_CLOSE_WRITE | IN_MOVED_TO | IN_DELETE | IN_MOVED_FROM);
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
