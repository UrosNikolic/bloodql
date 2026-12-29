// Only for the checks. Loaded into the app it makes every flush to the disk take SLOW_MS longer, as on a disk that is
// busy with something else, and writes into SLOW_LOG which thread waited for which file.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

static void late(int file) {
    const char *ms = getenv("SLOW_MS"), *log = getenv("SLOW_LOG");
    char link[64], path[512];
    snprintf(link, sizeof link, "/proc/self/fd/%d", file);
    ssize_t n = readlink(link, path, sizeof path - 1);
    path[n > 0 ? n : 0] = 0;
    FILE *out = log ? fopen(log, "a") : NULL;
    if (out) {
        fprintf(out, "%s %s\n", gettid() == getpid() ? "window" : "other", path);
        fclose(out);
    }
    long wait = ms ? atol(ms) : 0;
    nanosleep(&(struct timespec){ wait / 1000, wait % 1000 * 1000000 }, NULL);
}

int fsync(int file) {
    late(file);
    return ((int (*)(int))dlsym(RTLD_NEXT, "fsync"))(file);
}

int fdatasync(int file) {
    late(file);
    return ((int (*)(int))dlsym(RTLD_NEXT, "fdatasync"))(file);
}
