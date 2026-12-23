#include "process.h"

#include <errno.h>
#include <fcntl.h>
#include <spawn.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

static void private_pipe(int ends[2]) {
    if (pipe(ends) != 0) { ends[0] = ends[1] = -1; return; }
    fcntl(ends[0], F_SETFD, FD_CLOEXEC);
    fcntl(ends[1], F_SETFD, FD_CLOEXEC);
}

int run_program(const char *const *args, const char *input, char **output) {
    int in[2], out[2];
    private_pipe(in);
    private_pipe(out);
    posix_spawn_file_actions_t act;
    posix_spawn_file_actions_init(&act);
    posix_spawn_file_actions_adddup2(&act, in[0], 0);
    posix_spawn_file_actions_adddup2(&act, out[1], 1);
    posix_spawn_file_actions_addopen(&act, 2, "/dev/null", O_WRONLY, 0);
    pid_t pid = -1;
    int failed = posix_spawnp(&pid, args[0], &act, NULL, (char *const *)args, environ);
    posix_spawn_file_actions_destroy(&act);
    close(in[0]);
    close(out[1]);
    if (!failed && input) {
        size_t left = strlen(input);
        while (left) {
            ssize_t n = write(in[1], input, left);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break;
            input += n;
            left -= (size_t)n;
        }
    }
    close(in[1]);
    size_t len = 0, cap = 0;
    char *text = NULL;
    for (;;) {
        char part[1024];
        ssize_t n = failed ? 0 : read(out[0], part, sizeof part);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        if (len + (size_t)n + 1 > cap) {
            cap = (len + (size_t)n + 1) * 2;
            text = realloc(text, cap);
            if (!text) abort();
        }
        memcpy(text + len, part, (size_t)n);
        len += (size_t)n;
        text[len] = 0;
    }
    close(out[0]);
    if (output) *output = text; else free(text);
    if (failed) return -1;
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

pid_t start_program(const char *const *args, int *errors) {
    int err[2];
    private_pipe(err);
    posix_spawn_file_actions_t act;
    posix_spawn_file_actions_init(&act);
    posix_spawn_file_actions_addopen(&act, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&act, 1, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_adddup2(&act, err[1], 2);
    pid_t pid = -1;
    if (posix_spawnp(&pid, args[0], &act, NULL, (char *const *)args, environ) != 0) pid = -1;
    posix_spawn_file_actions_destroy(&act);
    close(err[1]);
    if (pid < 0) { close(err[0]); err[0] = -1; }
    if (errors) *errors = err[0]; else if (err[0] >= 0) close(err[0]);
    return pid;
}
