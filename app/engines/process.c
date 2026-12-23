#include "process.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

// A program started between making a pipe and marking it private would keep the pipe open.
static pthread_mutex_t starting = PTHREAD_MUTEX_INITIALIZER;

static void private_pipe(int ends[2]) {
    if (pipe(ends) != 0) { ends[0] = ends[1] = -1; return; }
    fcntl(ends[0], F_SETFD, FD_CLOEXEC);
    fcntl(ends[1], F_SETFD, FD_CLOEXEC);
}

int run_program(const char *const *args, const char *input, char **output) {
    int in[2], out[2];
    pthread_mutex_lock(&starting);
    private_pipe(in);
    private_pipe(out);
    posix_spawn_file_actions_t act;
    posix_spawn_file_actions_init(&act);
    posix_spawn_file_actions_adddup2(&act, in[0], 0);
    posix_spawn_file_actions_adddup2(&act, out[1], 1);
    posix_spawn_file_actions_addopen(&act, 2, "/dev/null", O_WRONLY, 0);
    pid_t pid = -1;
    int failed = posix_spawnp(&pid, args[0], &act, NULL, (char *const *)args, environ);
    pthread_mutex_unlock(&starting);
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

// Waits for a word from this app. When the app goes away without one, the pipe closes and the program is ended.
static void start_guard(Program *p) {
    int life[2];
    char number[24];
    snprintf(number, sizeof number, "%ld", (long)p->pid);
    const char *args[] = { "/bin/sh", "-c", "read -r done || kill \"$1\"", "bloodql-guard", number, NULL };
    private_pipe(life);
    posix_spawn_file_actions_t act;
    posix_spawn_file_actions_init(&act);
    posix_spawn_file_actions_adddup2(&act, life[0], 0);
    posix_spawn_file_actions_addopen(&act, 1, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&act, 2, "/dev/null", O_WRONLY, 0);
    // A closing terminal must not end the guard before the app.
    posix_spawnattr_t attr;
    posix_spawnattr_init(&attr);
    posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP);
    if (posix_spawn(&p->guard, args[0], &act, &attr, (char *const *)args, environ) != 0) p->guard = -1;
    posix_spawnattr_destroy(&attr);
    posix_spawn_file_actions_destroy(&act);
    close(life[0]);
    p->life = life[1];
}

Program start_program(const char *const *args) {
    Program p = { -1, -1, -1, -1 };
    int err[2];
    pthread_mutex_lock(&starting);
    private_pipe(err);
    posix_spawn_file_actions_t act;
    posix_spawn_file_actions_init(&act);
    posix_spawn_file_actions_addopen(&act, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addopen(&act, 1, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_adddup2(&act, err[1], 2);
    if (posix_spawnp(&p.pid, args[0], &act, NULL, (char *const *)args, environ) != 0) p.pid = -1;
    if (p.pid > 0) start_guard(&p);
    pthread_mutex_unlock(&starting);
    posix_spawn_file_actions_destroy(&act);
    close(err[1]);
    p.errors = err[0];
    return p;
}

static void collect(pid_t pid) {
    while (waitpid(pid, NULL, 0) < 0 && errno == EINTR) {}
}

void end_program(Program *p) {
    if (p->pid > 0) {
        kill(p->pid, SIGTERM);
        collect(p->pid);
    }
    if (p->guard > 0) {
        // Only now, when the program is gone. Its number cannot have gone to another one before this.
        ssize_t told = write(p->life, "done\n", 5);
        (void)told;
        close(p->life);
        collect(p->guard);
    } else if (p->life >= 0) close(p->life);
    if (p->errors >= 0) close(p->errors);
}

// The words are arguments of their own, so nothing in them is ever read as a command.
uint32_t bql_notify(const uint8_t *title, uint64_t title_len, const uint8_t *body, uint64_t body_len) {
    char *t = strndup((const char *)title, title_len), *b = strndup((const char *)body, body_len);
    if (!t || !b) abort();
#ifdef __APPLE__
    const char *args[] = { "/usr/bin/osascript", "-e", "on run argv", "-e", "display notification (item 2 of argv) with title (item 1 of argv)", "-e", "end run", "--", t, b, NULL };
#else
    const char *args[] = { "notify-send", "--app-name=BloodQL", "--", t, b, NULL };
#endif
    int code = run_program(args, NULL, NULL);
    free(t);
    free(b);
    return code == 0;
}

uint32_t bql_is_mac(void) {
#ifdef __APPLE__
    return 1;
#else
    return 0;
#endif
}

uint32_t bql_timer(uint32_t on, const uint8_t *name, uint64_t name_len, const uint8_t *file, uint64_t file_len) {
    char *n = strndup((const char *)name, name_len), *f = strndup((const char *)file, file_len);
    if (!n || !f) abort();
    int code;
#ifdef __APPLE__
    char domain[32], target[256];
    snprintf(domain, sizeof domain, "gui/%u", (unsigned)getuid());
    snprintf(target, sizeof target, "%s/%s", domain, n);
    // An older version of the same timer has to go first. It fails when there is none.
    const char *out[] = { "/bin/launchctl", "bootout", target, NULL };
    code = run_program(out, NULL, NULL);
    if (on) {
        const char *in[] = { "/bin/launchctl", "bootstrap", domain, f, NULL };
        code = run_program(in, NULL, NULL);
        // The old one may still be on its way out.
        for (int i = 0; code != 0 && i < 10; i++) { usleep(100000); code = run_program(in, NULL, NULL); }
    } else {
        code = 0;
    }
#else
    const char *reload[] = { "systemctl", "--user", "daemon-reload", NULL };
    const char *enable[] = { "systemctl", "--user", "enable", n, NULL };
    const char *again[] = { "systemctl", "--user", "restart", n, NULL };
    const char *disable[] = { "systemctl", "--user", "disable", "--now", n, NULL };
    if (on) {
        code = run_program(reload, NULL, NULL);
        if (code == 0) code = run_program(enable, NULL, NULL);
        if (code == 0) code = run_program(again, NULL, NULL);
    } else {
        code = run_program(disable, NULL, NULL);
    }
#endif
    free(n);
    free(f);
    return code == 0;
}
