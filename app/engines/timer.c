// Notifications, and timers of the system. systemd keeps them on Linux and launchd on a Mac.
#include "engine.h"
#include "process.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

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

static bool set_timer(bool on, const char *n, const char *f) {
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
    (void)f;
    return code == 0;
}

uint32_t bql_timer(uint32_t on, const uint8_t *name, uint64_t name_len, const uint8_t *file, uint64_t file_len) {
    char *n = strndup((const char *)name, name_len), *f = strndup((const char *)file, file_len);
    if (!n || !f) abort();
    bool good = set_timer(on, n, f);
    free(n);
    free(f);
    return good;
}

// The same through a session, so the window never waits for the system. The target is the timer's name.
static bool timer_open(Session *s, Result *r) {
    (void)r;
    s->conn = s;
    return true;
}

static void timer_run(Session *s, Request *q, Result *r) {
    const Statement *st = &q->list[0];
    if (strcmp(st->sql, "now") == 0) {
        // The program itself, the way the system starts it. It writes down how it went.
        const char *args[] = { s->target, "run", st->params ? st->values[0] : "", NULL };
        if (run_program(args, NULL, NULL) < 0) result_fail(r, BQL_ERROR, "The program could not be started.");
        return;
    }
    if (!set_timer(strcmp(st->sql, "on") == 0, s->target, st->params ? st->values[0] : "")) result_fail(r, BQL_ERROR, "The system did not take the schedule.");
}

static void timer_close(Session *s) { s->conn = NULL; }
static void timer_cancel(Session *s) { (void)s; }

const Engine timer_engine = { timer_open, timer_run, timer_close, timer_cancel, true };
