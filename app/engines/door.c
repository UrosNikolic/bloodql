// Asks the system whether somebody typed the password of this account, for opening a window that locked itself. PAM is
// looked for when it is needed, so nothing depends on it. The password is never kept.
#include "engine.h"

#include <dlfcn.h>
#include <pwd.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// The same on Linux and macOS, so no header is needed.
struct pam_message { int msg_style; const char *msg; };
struct pam_response { char *resp; int resp_retcode; };
struct pam_conv { int (*conv)(int, const struct pam_message **, struct pam_response **, void *); void *appdata_ptr; };
typedef struct pam_handle pam_handle_t;
enum { ECHO_OFF = 1, ECHO_ON = 2, CONV_ERROR = 19, MOST_MESSAGES = 32 };

static int talk(int n, const struct pam_message **asked, struct pam_response **out, void *password) {
    if (n <= 0 || n > MOST_MESSAGES) return CONV_ERROR;
    struct pam_response *all = calloc((size_t)n, sizeof *all);
    if (!all) return CONV_ERROR;
    for (int i = 0; i < n; i++) if (asked[i]->msg_style == ECHO_OFF || asked[i]->msg_style == ECHO_ON) all[i].resp = strdup(asked[i]->msg_style == ECHO_OFF ? password : "");
    *out = all;
    return 0;
}

static bool door_open(Session *s, Result *r) { (void)r; s->conn = s; return true; }
static void door_close(Session *s) { s->conn = NULL; }
static void door_cancel(Session *s) { (void)s; }

static void no_door(Result *r) {
    result_fail(r, BQL_ERROR, "This computer cannot check your password here.");
    free(r->code);
    r->code = copy_text("NODOOR");
}

static void door_run(Session *s, Request *q, Result *r) {
    (void)s;
    char *password = q->list[0].params ? (char *)q->list[0].values[0] : NULL;
    if (!password) { result_fail(r, BQL_ERROR, "Type your password."); return; }
#ifdef __APPLE__
    static const char *const libraries[] = { "libpam.2.dylib", "libpam.dylib", NULL };
    static const char *const services[] = { "checkpw", "authorization", "login", NULL };
#else
    static const char *const libraries[] = { "libpam.so.0", NULL };
    static const char *const services[] = { "system-auth", "common-auth", "login", NULL };
#endif
    void *lib = NULL;
    for (size_t i = 0; libraries[i] && !lib; i++) lib = dlopen(libraries[i], RTLD_NOW | RTLD_LOCAL);
    struct passwd *me = getpwuid(getuid());
    if (!lib || !me) { no_door(r); return; }
    int (*start)(const char *, const char *, const struct pam_conv *, pam_handle_t **);
    int (*start_in)(const char *, const char *, const struct pam_conv *, const char *, pam_handle_t **);
    int (*check)(pam_handle_t *, int), (*end)(pam_handle_t *, int);
    *(void **)&start = dlsym(lib, "pam_start");
    *(void **)&start_in = dlsym(lib, "pam_start_confdir");
    *(void **)&check = dlsym(lib, "pam_authenticate");
    *(void **)&end = dlsym(lib, "pam_end");
    // The tests have rules of their own, so nobody's real account is touched. Whoever can set this for the program can
    // read everything it could show anyway.
    const char *rules = getenv("BLOODQL_PAM"), *service = NULL;
    for (size_t i = 0; services[i] && !service && !rules; i++) {
        char path[64] = "/etc/pam.d/";
        strncat(path, services[i], sizeof path - strlen(path) - 1);
        if (access(path, R_OK) == 0) service = services[i];
    }
    if (!start || !check || !end || (rules && !start_in) || (!rules && !service)) { dlclose(lib); no_door(r); return; }
    struct pam_conv conv = { talk, password };
    pam_handle_t *h = NULL;
    int code = rules ? start_in("bloodql", me->pw_name, &conv, rules, &h) : start(service, me->pw_name, &conv, &h);
    if (code == 0) code = check(h, 0);
    if (h) end(h, code);
    dlclose(lib);
    for (volatile char *p = password; *p; p++) *p = 0;
    if (code != 0) result_fail(r, BQL_ERROR, "That is not the password of this account.");
}

const Engine door_engine = { .open = door_open, .run = door_run, .close = door_close, .cancel = door_cancel };
