// What happens before a session is ready, which is getting its password and running what a person wants in each one.
#include "begin.h"
#include "process.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

extern char **environ;

enum { MOST_WAIT = 120, MOST_PASSWORD = 16384 };

typedef struct Given {
    struct Given *next;
    char *command, *password;
} Given;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static Given *given;

static void wipe(char *text, size_t len) { for (volatile char *p = text; len--; p++) *p = 0; }

static bool leaving(Session *s) {
    pthread_mutex_lock(&s->lock);
    bool yes = s->closing || s->cancelled;
    pthread_mutex_unlock(&s->lock);
    return yes;
}

static void refuse(Result *r, const char *why) {
    result_fail(r, BQL_LOST, why);
    free(r->code);
    r->code = copy_text("command");
}

// The last line with something in it. What a shell says on its way in comes before.
static char *last_line(char *text) {
    size_t end = strlen(text);
    while (end && (text[end - 1] == '\n' || text[end - 1] == '\r')) end--;
    size_t from = end;
    while (from && text[from - 1] != '\n') from--;
    text[end] = 0;
    return text + from;
}

// Runs the command the way a terminal of this person would, so programs in their own folders are found.
static char *ask(Session *s, const char *command, Result *r) {
    const char *shell = getenv("SHELL");
    if (!shell || *shell != '/' || access(shell, X_OK) != 0) shell = "/bin/sh";
    const char *args[] = { shell, "-lc", command, NULL };
    int out[2];
    if (pipe(out) != 0) { refuse(r, "The command for the password could not be started."); return NULL; }
    fcntl(out[0], F_SETFD, FD_CLOEXEC);
    fcntl(out[1], F_SETFD, FD_CLOEXEC);
    Program run = start_tool(args, environ, NULL, out[1]);
    close(out[1]);
    char *text = calloc(1, MOST_PASSWORD), said[600] = "";
    if (!text) abort();
    size_t len = 0, told = 0;
    bool open = run.pid > 0, errors = open, late = false, left = false;
    time_t began = time(NULL);
    while (open && !late && !left) {
        struct pollfd p[2] = { { .fd = out[0], .events = POLLIN }, { .fd = errors ? run.errors : -1, .events = POLLIN } };
        if (poll(p, 2, 100) > 0) {
            if (p[0].revents) {
                char more[1024];
                ssize_t n = read(out[0], more, sizeof more);
                if (n <= 0 && !(n < 0 && errno == EINTR)) open = false;
                // More than this is no password. The end of it is what counts.
                if (n > 0 && len + (size_t)n >= MOST_PASSWORD) len = 0;
                if (n > 0) { memcpy(text + len, more, (size_t)n); len += (size_t)n; }
                text[len] = 0;
                wipe(more, sizeof more);
            }
            if (errors && p[1].revents) {
                char more[400];
                ssize_t n = read(run.errors, more, sizeof more);
                if (n <= 0) errors = false;
                for (ssize_t i = 0; i < n && told + 1 < sizeof said; i++) said[told++] = more[i];
                said[told] = 0;
            }
        }
        late = time(NULL) - began > MOST_WAIT;
        left = leaving(s);
    }
    // Its last words can come after its output has ended.
    while (errors && !late && !left && told + 1 < sizeof said) {
        struct pollfd p = { .fd = run.errors, .events = POLLIN };
        if (poll(&p, 1, 200) <= 0) break;
        ssize_t n = read(run.errors, said + told, sizeof said - 1 - told);
        if (n <= 0) break;
        told += (size_t)n;
        said[told] = 0;
    }
    close(out[0]);
    int code = run.pid > 0 && !late && !left ? program_code(&run) : -1;
    end_program(&run);
    char *line = last_line(text), *password = NULL;
    char why[900];
    // Many programs print a warning first and what went wrong at the end.
    const char *last = last_line(said);
    if (left) refuse(r, "Stopped.");
    else if (late) refuse(r, "The command for the password took longer than two minutes, so it was stopped.");
    else if (code != 0) {
        snprintf(why, sizeof why, "The command for the password did not work. %s", *last ? last : code == 127 ? "There is no such program." : "It says nothing about why.");
        refuse(r, why);
    } else if (!*line) refuse(r, "The command for the password printed nothing.");
    else password = copy_text(line);
    wipe(text, MOST_PASSWORD);
    free(text);
    return password;
}

char *command_password(Session *s, const char *command, bool again, bool *kept, Result *r) {
    *kept = false;
    // Tabs that open together wait here, so a person is asked for their fingerprint once and not for each of them.
    pthread_mutex_lock(&lock);
    Given *g = given;
    while (g && strcmp(g->command, command)) g = g->next;
    if (g && !again) {
        char *out = copy_text(g->password);
        pthread_mutex_unlock(&lock);
        *kept = true;
        return out;
    }
    char *password = ask(s, command, r);
    if (password) {
        if (!g) {
            g = calloc(1, sizeof *g);
            if (!g) abort();
            g->command = copy_text(command);
            g->next = given;
            given = g;
        } else {
            wipe(g->password, strlen(g->password));
            free(g->password);
        }
        g->password = copy_text(password);
    }
    pthread_mutex_unlock(&lock);
    return password;
}
