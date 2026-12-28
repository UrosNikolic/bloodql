// Notifications, and timers of the system. systemd keeps them on Linux and launchd on a Mac.
#include "engine.h"
#include "letters.h"
#include "process.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

uint32_t bql_alive(uint32_t pid) { return pid ? kill((pid_t)pid, 0) == 0 || errno == EPERM : (uint32_t)getpid(); }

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

typedef struct { char *a, *b; } Words;

static void *told_main(void *arg) {
    Words *w = arg;
    bql_notify((const uint8_t *)w->a, strlen(w->a), (const uint8_t *)w->b, strlen(w->b));
    free(w->a);
    free(w->b);
    free(w);
    return NULL;
}

static void *reveal_main(void *arg) {
    Words *w = arg;
#ifdef __APPLE__
    const char *args[] = { "/usr/bin/open", "-R", w->a, NULL };
    run_program(args, NULL, NULL);
#else
    // Most programs for files can mark one. Where none can, its folder opens.
    char list[4200], *p = list;
    p += snprintf(list, sizeof list, "array:string:file://");
    for (const unsigned char *c = (const unsigned char *)w->a; *c && p < list + sizeof list - 5; c++) {
        if ((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || strchr("/-._~", *c)) *p++ = (char)*c;
        else p += sprintf(p, "%%%02X", *c);
    }
    *p = 0;
    const char *mark[] = { "dbus-send", "--session", "--print-reply", "--dest=org.freedesktop.FileManager1", "/org/freedesktop/FileManager1", "org.freedesktop.FileManager1.ShowItems", list, "string:", NULL };
    if (run_program(mark, NULL, NULL) != 0) {
        char *slash = strrchr(w->a, '/');
        if (slash && slash != w->a) *slash = 0;
        const char *args[] = { "xdg-open", w->a, NULL };
        run_program(args, NULL, NULL);
    }
#endif
    free(w->a);
    free(w->b);
    free(w);
    return NULL;
}

static void apart(void *(*does)(void *), const uint8_t *a, uint64_t a_len, const uint8_t *b, uint64_t b_len) {
    Words *w = malloc(sizeof *w);
    if (!w) abort();
    w->a = strndup((const char *)a, a_len);
    w->b = strndup((const char *)b, b_len);
    if (!w->a || !w->b) abort();
    pthread_t thread;
    if (pthread_create(&thread, NULL, does, w) != 0) { free(w->a); free(w->b); free(w); return; }
    pthread_detach(thread);
}

void bql_told(const uint8_t *title, uint64_t title_len, const uint8_t *body, uint64_t body_len) { apart(told_main, title, title_len, body, body_len); }

void bql_reveal(const uint8_t *path, uint64_t len) { apart(reveal_main, path, len, (const uint8_t *)"", 0); }

static void *visit_main(void *arg) {
    Words *w = arg;
#ifdef __APPLE__
    const char *args[] = { "/usr/bin/open", w->a, NULL };
#else
    const char *args[] = { "xdg-open", w->a, NULL };
#endif
    run_program(args, NULL, NULL);
    free(w->a);
    free(w->b);
    free(w);
    return NULL;
}

// A file in the program that this computer uses for it. Only kinds that are looked at, since others can run.
void bql_view(const uint8_t *path, uint64_t len) {
    static const char *const kinds[] = { "png", "jpg", "jpeg", "gif", "webp", "avif", "heic", "ico", "pdf", "txt", "md", "csv", "tsv", "json", "xlsx", "mp3", "wav", "ogg", "m4a", "mp4", "mov", "webm" };
    if (len < 3 || *path != '/') return;
    for (size_t i = 0; i < sizeof kinds / sizeof *kinds; i++) {
        size_t n = strlen(kinds[i]);
        if (len > n + 1 && path[len - n - 1] == '.' && !strncasecmp((const char *)path + len - n, kinds[i], n)) { apart(visit_main, path, len, (const uint8_t *)"", 0); return; }
    }
}

// Only a page of the web, so nothing else can be started this way.
void bql_visit(const uint8_t *url, uint64_t len) { if (len > 8 && memcmp(url, "https://", 8) == 0) apart(visit_main, url, len, (const uint8_t *)"", 0); }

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

// Neovim runs with everything of the person, so a theme from any plugin is there. It writes its colours to a file.
static int ask_nvim(const char *theme, const char *file) {
    static const char *const ask =
        "lua local want = vim.env.BLOODQL_THEME "
        "if want ~= '' and not pcall(vim.cmd.colorscheme, want) then os.exit(3) end "
        "local f = io.open(vim.env.BLOODQL_OUT, 'w') f:write(vim.g.colors_name or '', '\\t', vim.o.background, '\\n') "
        "for _, n in ipairs({'Normal','NormalNC','NormalFloat','CursorLine','DiagnosticError','ErrorMsg','Error','Statement','Keyword','String','Number','Constant','Function','Identifier','Special'}) do "
        "local h = vim.api.nvim_get_hl(0, {name = n, link = false}) "
        "f:write(n, ' ', h.fg and string.format('#%06x', h.fg) or '-', ' ', h.bg and string.format('#%06x', h.bg) or '-', '\\n') end f:close() "
        // Straight out, so no plugin saves a session or anything else on the way.
        "os.exit(0)";
    // An app started from the desktop knows fewer folders than a terminal. A plugin that asks something would wait for ever.
    static const char *const run =
        "PATH=\"$PATH:/opt/homebrew/bin:/usr/local/bin:$HOME/.local/bin:$HOME/.local/share/mise/shims\"; command -v nvim >/dev/null || exit 9; "
        "export BLOODQL_THEME=\"$1\" BLOODQL_OUT=\"$2\"; "
        "nvim --headless -n -i NONE -c \"$3\" -c 'lua os.exit(4)' </dev/null >/dev/null 2>&1 & p=$!; "
        "(sleep 8; kill $p) >/dev/null 2>&1 & k=$!; wait $p; c=$?; kill $k 2>/dev/null; exit $c";
    const char *args[] = { "/bin/sh", "-c", run, "bloodql", theme, file, ask, NULL };
    return run_program(args, NULL, NULL);
}

// Whether the computer is set to dark. The portal knows on every desktop, the settings of GNOME on most.
static int is_dark(void) {
#ifdef __APPLE__
    const char *args[] = { "/bin/sh", "-c", "defaults read -g AppleInterfaceStyle 2>/dev/null; exit 0", NULL };
#else
    const char *args[] = { "/bin/sh", "-c",
        "timeout 2 dbus-send --session --print-reply=literal --dest=org.freedesktop.portal.Desktop /org/freedesktop/portal/desktop "
        "org.freedesktop.portal.Settings.Read string:org.freedesktop.appearance string:color-scheme 2>/dev/null | sed -n 's/.*uint32 1.*/Dark/p; s/.*uint32 2.*/Light/p' | grep . "
        "|| timeout 2 gsettings get org.gnome.desktop.interface color-scheme 2>/dev/null | sed 's/.*prefer-dark.*/Dark/' | grep . || exit 9", NULL };
#endif
    char *said = NULL;
    int code = run_program(args, NULL, &said);
    int dark = code != 0 ? -1 : said && strncmp(said, "Dark", 4) == 0;
    free(said);
    return dark;
}

// Whether somebody asked the computer for less motion. One that does not know says no.
static int is_still(void) {
#ifdef __APPLE__
    const char *args[] = { "/bin/sh", "-c", "{ defaults read com.apple.universalaccess reduceMotion; defaults read com.apple.Accessibility ReduceMotionEnabled; } 2>/dev/null | grep -m1 -x 1; exit 0", NULL };
#else
    const char *args[] = { "/bin/sh", "-c",
        "{ timeout 2 dbus-send --session --print-reply=literal --dest=org.freedesktop.portal.Desktop /org/freedesktop/portal/desktop "
        "org.freedesktop.portal.Settings.Read string:org.freedesktop.appearance string:reduced-motion | sed -n 's/.*uint32 1.*/1/p'; "
        "timeout 2 gsettings get org.gnome.desktop.interface enable-animations | sed -n 's/^false$/1/p'; } 2>/dev/null | grep -m1 -x 1; exit 0", NULL };
#endif
    char *said = NULL;
    int code = run_program(args, NULL, &said);
    int still = code == 0 && said && said[0] == '1';
    free(said);
    return still;
}

static void timer_run(Session *s, Request *q, Result *r) {
    const Statement *st = &q->list[0];
    if (strcmp(st->sql, "dark") == 0) {
        int dark = is_dark();
        if (dark < 0) result_fail(r, BQL_ERROR, "The computer does not say whether it is dark.");
        else r->affected = dark;
        return;
    }
    if (strcmp(st->sql, "still") == 0) { r->affected = is_still(); return; }
    if (strcmp(st->sql, "colors") == 0) {
        int code = ask_nvim(st->values[0], s->target);
        if (code == 9) result_fail(r, BQL_ERROR, "Neovim is not installed here.");
        else if (code == 3) result_fail(r, BQL_ERROR, "Neovim has no theme with this name.");
        else if (code != 0) result_fail(r, BQL_ERROR, "Neovim did not answer.");
        return;
    }
    if (strcmp(st->sql, "fonts") == 0) {
        if (fonts_write(s->target) < 0) result_fail(r, BQL_ERROR, "The fonts of this computer could not be read.");
        return;
    }
    if (strcmp(st->sql, "letters") == 0) {
        const char *wrong = st->params == 3 ? fonts_make(st->values[0], st->values[1], st->values[2], s->target) : "The fonts are missing.";
        if (wrong) result_fail(r, BQL_ERROR, wrong);
        return;
    }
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

const Engine timer_engine = { timer_open, timer_run, timer_close, timer_cancel, .finishes = true, .loader = NULL };
