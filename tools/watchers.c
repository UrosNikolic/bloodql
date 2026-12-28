// Watches a folder on a system that has no watcher left, from the start or for a later folder. Given an empty folder.
#include <fcntl.h>
#include <stdio.h>
#include <sys/inotify.h>
#include <errno.h>
static int none_left, folders_left;
static int make(int flags) { return none_left ? (errno = EMFILE, -1) : inotify_init1(flags); }
static int add(int in, const char *path, unsigned what) { return folders_left-- > 0 ? inotify_add_watch(in, path, what) : (errno = ENOSPC, -1); }
#define inotify_init1 make
#define inotify_add_watch add
#include "../app/engines/watch.c"

static bool wakes(int fd) { struct pollfd p = {.fd = fd, .events = POLLIN}; return poll(&p, 1, 2500) == 1; }
static void put(const char *path, const char *text) { FILE *f = fopen(path, "w"); fputs(text, f); fclose(f); }

int main(int n, char **v) {
    if (n < 3) return 2;
    // With `first` nothing can be watched at all, otherwise only the first of two folders.
    none_left = v[2][0] == 'f';
    folders_left = 1;
    char one[4096], two[4096];
    snprintf(one, sizeof one, "%s/one", v[1]), snprintf(two, sizeof two, "%s/two", v[1]);
    mkdir(one, 0700), mkdir(two, 0700);
    int fd = bql_watch((const uint8_t *)one, strlen(one)), same = bql_watch((const uint8_t *)two, strlen(two));
    int bad = fd < 0 || fd != same;
    bad |= (wakes(fd) && bql_watched()) << 1;
    const char *places[] = {one, two};
    for (int i = 0; i < 2; i++) {
        char file[4200];
        snprintf(file, sizeof file, "%s/a.toml", places[i]);
        put(file, "1");
        bad |= !(wakes(fd) && bql_watched()) << (2 + 3 * i);
        put(file, "2");
        bad |= !(wakes(fd) && bql_watched()) << (3 + 3 * i);
        unlink(file);
        bad |= !(wakes(fd) && bql_watched()) << (4 + 3 * i);
    }
    bad |= (wakes(fd) && bql_watched()) << 8;
    printf("%s %x\n", v[2], bad);
    return bad != 0;
}
