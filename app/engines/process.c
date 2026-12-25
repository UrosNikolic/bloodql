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
    snprintf(number, sizeof number, "%s%ld", p->group ? "-" : "", (long)p->pid);
    const char *args[] = { "/bin/sh", "-c", "read -r done || kill -- \"$1\"", "bloodql-guard", number, NULL };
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

Program start_program(const char *const *args) { return start_tool(args, environ, NULL, -1); }

static Program start_any(const char *const *args, char *const *env, const char *told, int out, bool group) {
    Program p = { -1, -1, -1, -1, group };
    int err[2], tell[2] = { -1, -1 };
    pthread_mutex_lock(&starting);
    private_pipe(err);
    if (told) private_pipe(tell);
    posix_spawn_file_actions_t act;
    posix_spawn_file_actions_init(&act);
    posix_spawn_file_actions_addopen(&act, 0, "/dev/null", O_RDONLY, 0);
    if (out >= 0) posix_spawn_file_actions_adddup2(&act, out, 1); else posix_spawn_file_actions_addopen(&act, 1, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_adddup2(&act, err[1], 2);
    // The copy has another number than the pipe has here, or it would be closed with it.
    if (told && tell[0] != 3) posix_spawn_file_actions_adddup2(&act, tell[0], 3);
    if (told && tell[0] == 3) fcntl(3, F_SETFD, 0);
    posix_spawnattr_t attr;
    posix_spawnattr_init(&attr);
    if (group) posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP);
    if (posix_spawnp(&p.pid, args[0], &act, &attr, (char *const *)args, env) != 0) p.pid = -1;
    posix_spawnattr_destroy(&attr);
    if (p.pid > 0) start_guard(&p);
    pthread_mutex_unlock(&starting);
    posix_spawn_file_actions_destroy(&act);
    close(err[1]);
    p.errors = err[0];
    if (told) {
        close(tell[0]);
        // A pipe holds far more than the few lines that are told, so this never waits.
        if (p.pid > 0) { ssize_t n = write(tell[1], told, strlen(told)); (void)n; }
        close(tell[1]);
    }
    return p;
}

Program start_tool(const char *const *args, char *const *env, const char *told, int out) { return start_any(args, env, told, out, false); }

Program start_line(const char *line) {
    const char *shell = getenv("SHELL");
    if (!shell || *shell != '/' || access(shell, X_OK) != 0) shell = "/bin/sh";
    const char *args[] = { shell, "-lc", line, NULL };
    return start_any(args, environ, NULL, -1, true);
}

static void *listen_to(void *arg) {
    char more[4096];
    int fd = (int)(intptr_t)arg;
    for (ssize_t n = 1; n > 0 || (n < 0 && errno == EINTR); ) n = read(fd, more, sizeof more);
    close(fd);
    return NULL;
}

void hush_program(Program *p) {
    pthread_t thread;
    pthread_attr_t attr;
    if (p->errors < 0) return;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    pthread_attr_setstacksize(&attr, 64u << 10);
    if (pthread_create(&thread, &attr, listen_to, (void *)(intptr_t)p->errors) == 0) p->errors = -1;
    pthread_attr_destroy(&attr);
}

int program_code(Program *p) {
    int status = 0;
    if (p->pid <= 0) return -1;
    while (waitpid(p->pid, &status, 0) < 0) if (errno != EINTR) { status = -1; break; }
    p->pid = -1;
    return status != -1 && WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

static void collect(pid_t pid) {
    while (waitpid(pid, NULL, 0) < 0 && errno == EINTR) {}
}

void end_program(Program *p) {
    if (p->pid > 0) {
        kill(p->group ? -p->pid : p->pid, SIGTERM);
        // A program of somebody else may not listen.
        for (int i = 0; p->group && i < 100 && waitpid(p->pid, NULL, WNOHANG) == 0; i++) {
            if (i == 99) kill(-p->pid, SIGKILL);
            usleep(20000);
        }
        if (!p->group || waitpid(p->pid, NULL, WNOHANG) == 0) collect(p->pid);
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

static Pipes start_both(const char *const *args, char *const *env, int *errors) {
    Pipes p = { -1, -1, -1 };
    int in[2], out[2], err[2] = { -1, -1 };
    pthread_mutex_lock(&starting);
    private_pipe(in);
    private_pipe(out);
    if (errors) private_pipe(err);
    posix_spawn_file_actions_t act;
    posix_spawn_file_actions_init(&act);
    posix_spawn_file_actions_adddup2(&act, in[0], 0);
    posix_spawn_file_actions_adddup2(&act, out[1], 1);
    if (errors) posix_spawn_file_actions_adddup2(&act, err[1], 2);
    // In a group of its own, so a key pressed in the terminal only ends this program, and the other sees its input close.
    posix_spawnattr_t attr;
    posix_spawnattr_init(&attr);
    sigset_t usual;
    sigemptyset(&usual);
    sigaddset(&usual, SIGPIPE);
    posix_spawnattr_setsigdefault(&attr, &usual);
    posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP | POSIX_SPAWN_SETSIGDEF);
    if (in[0] < 0 || out[0] < 0 || (errors ? posix_spawnp : posix_spawn)(&p.pid, args[0], &act, &attr, (char *const *)args, env) != 0) p.pid = -1;
    pthread_mutex_unlock(&starting);
    posix_spawnattr_destroy(&attr);
    posix_spawn_file_actions_destroy(&act);
    if (in[0] >= 0) close(in[0]);
    if (out[1] >= 0) close(out[1]);
    if (errors) { if (err[1] >= 0) close(err[1]); *errors = err[0]; }
    p.in = in[1];
    p.out = out[0];
    return p;
}

Pipes start_pipes(const char *const *args) { return start_both(args, environ, NULL); }

Pipes start_talk(const char *const *args, char *const *env, int *errors) { return start_both(args, env, errors); }

void end_pipes(Pipes *p) {
    if (p->in >= 0) close(p->in);
    if (p->out >= 0) close(p->out);
    p->in = p->out = -1;
    if (p->pid <= 0) return;
    for (int i = 0; i < 100; i++) {
        pid_t done = waitpid(p->pid, NULL, WNOHANG);
        if (done == p->pid || (done < 0 && errno != EINTR)) { p->pid = -1; return; }
        usleep(20000);
    }
    kill(p->pid, SIGTERM);
    collect(p->pid);
    p->pid = -1;
}
