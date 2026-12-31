// The window of the system in which a person picks a file. A Mac has one, and on Linux the desktop portal opens the one
// of the desktop, so it looks and works like in every other program there.
#include "engine.h"

#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// What is asked for. `kinds` is what such files are called, a stroke and
// the endings they usually have, with spaces between. It is empty for any file, and a dot shows the hidden ones as well.
typedef struct { const char *what, *title, *folder, *name, *kinds, *label; } Want;

static const char *or_none(const char *text) { return text ? text : ""; }

static bool stopped(Session *s) {
    pthread_mutex_lock(&s->lock);
    bool stop = s->cancelled || s->closing;
    pthread_mutex_unlock(&s->lock);
    return stop;
}

static void picked(Result *r, const char *path) {
    result_columns(r, 1);
    result_called(r, 0, "path");
    if (path && *path) { result_value(r, path, strlen(path), false); r->rows = 1; }
}

#ifdef __APPLE__
#include <dispatch/dispatch.h>
#include <objc/message.h>
#include <objc/runtime.h>

typedef struct {
    const Want *want;
    dispatch_semaphore_t done;
    id panel;
    char *path;
} Panel;

static id text_of(const char *text) {
    return ((id (*)(id, SEL, const char *))objc_msgSend)((id)objc_getClass("NSString"), sel_registerName("stringWithUTF8String:"), text);
}
static void set_text(id to, const char *name, const char *text) { ((void (*)(id, SEL, id))objc_msgSend)(to, sel_registerName(name), text_of(text)); }
static void set_flag(id to, const char *name, bool on) { ((void (*)(id, SEL, BOOL))objc_msgSend)(to, sel_registerName(name), on ? YES : NO); }

// The path as a person would type it. A Mac gives the accents of a name as letters of their own, and then one file would have two paths.
static char *path_of(id url, bool new) {
    id text = ((id (*)(id, SEL))objc_msgSend)(((id (*)(id, SEL))objc_msgSend)(url, sel_registerName("path")), sel_registerName("precomposedStringWithCanonicalMapping"));
    const char *typed = text ? ((const char *(*)(id, SEL))objc_msgSend)(text, sel_registerName("UTF8String")) : NULL;
    // Some disks of other systems know the file only by the letters it was given with.
    if (typed && (new || access(typed, F_OK) == 0)) return strdup(typed);
    const char *given = ((const char *(*)(id, SEL))objc_msgSend)(url, sel_registerName("fileSystemRepresentation"));
    return given ? strdup(given) : NULL;
}

// Every window of a Mac belongs to its first thread.
static void show(void *arg) {
    Panel *p = arg;
    bool save = !strcmp(p->want->what, "save"), folder = !strcmp(p->want->what, "folder");
    id panel = ((id (*)(id, SEL))objc_msgSend)((id)objc_getClass(save ? "NSSavePanel" : "NSOpenPanel"), sel_registerName(save ? "savePanel" : "openPanel"));
    if (!panel) { dispatch_semaphore_signal(p->done); return; }
    p->panel = ((id (*)(id, SEL))objc_msgSend)(panel, sel_registerName("retain"));
    set_text(panel, "setMessage:", p->want->title);
    set_text(panel, "setPrompt:", p->want->label);
    // Keys and settings are often in a folder whose name begins with a dot.
    set_flag(panel, "setShowsHiddenFiles:", !strcmp(p->want->kinds, "."));
    if (save) set_text(panel, "setNameFieldStringValue:", p->want->name);
    else {
        set_flag(panel, "setCanChooseFiles:", !folder);
        set_flag(panel, "setCanChooseDirectories:", folder);
        set_flag(panel, "setAllowsMultipleSelection:", false);
    }
    if (*p->want->folder) {
        id url = ((id (*)(id, SEL, id, BOOL))objc_msgSend)((id)objc_getClass("NSURL"), sel_registerName("fileURLWithPath:isDirectory:"), text_of(p->want->folder), YES);
        ((void (*)(id, SEL, id))objc_msgSend)(panel, sel_registerName("setDirectoryURL:"), url);
    }
    void (^answer)(long) = ^(long code) {
        if (code == 1) {
            id url = ((id (*)(id, SEL))objc_msgSend)(p->panel, sel_registerName("URL"));
            if (url) p->path = path_of(url, save);
        }
        ((void (*)(id, SEL))objc_msgSend)(p->panel, sel_registerName("release"));
        p->panel = NULL;
        dispatch_semaphore_signal(p->done);
    };
    ((void (*)(id, SEL, void (^)(long)))objc_msgSend)(panel, sel_registerName("beginWithCompletionHandler:"), answer);
}

static void leave(void *arg) {
    Panel *p = arg;
    if (p->panel) ((void (*)(id, SEL, id))objc_msgSend)(p->panel, sel_registerName("cancel:"), NULL);
}

static void ask(Session *s, const Want *want, Result *r) {
    Panel p = { want, dispatch_semaphore_create(0), NULL, NULL };
    bool left = false;
    dispatch_async_f(dispatch_get_main_queue(), &p, show);
    while (dispatch_semaphore_wait(p.done, dispatch_time(DISPATCH_TIME_NOW, 200 * NSEC_PER_MSEC)) != 0)
        if (!left && stopped(s)) { left = true; dispatch_async_f(dispatch_get_main_queue(), &p, leave); }
    dispatch_release(p.done);
    picked(r, p.path);
    free(p.path);
}
#else
#include "../../pkg/ui/linux/dbus_linux.h"

#define PORTAL "org.freedesktop.portal.Desktop"
#define PLACE "/org/freedesktop/portal/desktop"
#define REQUEST "org.freedesktop.portal.Request"

#define DECLARE(gives, name, takes) static gives (*name##_) takes;
DBUS_FUNCTIONS(DECLARE)
#undef DECLARE
static DBusMessage *(*pop_message)(DBusConnection *);

static bool bus_load(void) {
    static pthread_mutex_t once = PTHREAD_MUTEX_INITIALIZER;
    static int state;
    pthread_mutex_lock(&once);
    if (!state) {
        void *lib = dlopen("libdbus-1.so.3", RTLD_NOW | RTLD_LOCAL);
        bool all = lib != NULL;
#define FIND(gives, name, takes) if (all) { *(void **)&name##_ = dlsym(lib, #name); all = name##_ != NULL; }
        DBUS_FUNCTIONS(FIND)
#undef FIND
        if (all) { *(void **)&pop_message = dlsym(lib, "dbus_connection_pop_message"); all = pop_message && dbus_threads_init_default_(); }
        state = all ? 1 : -1;
    }
    bool good = state > 0;
    pthread_mutex_unlock(&once);
    return good;
}

// One option with its name, which every kind of value has around it.
static void option(DBusMessageIter *all, const char *name, const char *kind, void (*fill)(DBusMessageIter *, const void *), const void *with) {
    DBusMessageIter entry, value;
    dbus_message_iter_open_container_(all, DBUS_TYPE_DICT_ENTRY, NULL, &entry);
    dbus_message_iter_append_basic_(&entry, DBUS_TYPE_STRING, &name);
    dbus_message_iter_open_container_(&entry, DBUS_TYPE_VARIANT, kind, &value);
    fill(&value, with);
    dbus_message_iter_close_container_(&entry, &value);
    dbus_message_iter_close_container_(all, &entry);
}

static void put_text(DBusMessageIter *to, const void *text) { dbus_message_iter_append_basic_(to, DBUS_TYPE_STRING, &text); }
static void put_yes(DBusMessageIter *to, const void *with) { (void)with; dbus_bool_t yes = 1; dbus_message_iter_append_basic_(to, DBUS_TYPE_BOOLEAN, &yes); }

// A path is bytes with a zero at the end, since its letters may be of any encoding.
static void put_path(DBusMessageIter *to, const void *path) {
    DBusMessageIter bytes;
    dbus_message_iter_open_container_(to, DBUS_TYPE_ARRAY, "y", &bytes);
    for (const char *c = path;; c++) { unsigned char byte = (unsigned char)*c; dbus_message_iter_append_basic_(&bytes, 'y', &byte); if (!*c) break; }
    dbus_message_iter_close_container_(to, &bytes);
}

static void put_filter(DBusMessageIter *list, const char *name, const char *kinds) {
    DBusMessageIter one, globs, glob;
    dbus_message_iter_open_container_(list, DBUS_TYPE_STRUCT, NULL, &one);
    dbus_message_iter_append_basic_(&one, DBUS_TYPE_STRING, &name);
    dbus_message_iter_open_container_(&one, DBUS_TYPE_ARRAY, "(us)", &globs);
    for (const char *c = kinds; *c;) {
        size_t n = strcspn(c, " ");
        // Case counts in these, so every letter stands for both.
        char pattern[128] = "*.", *p = pattern + 2;
        const char *text = pattern;
        if (n == 1 && *c == '*') strcpy(pattern, "*");
        else {
            for (size_t i = 0; i < n && i < 20; i++) {
                if (c[i] >= 'a' && c[i] <= 'z') p += sprintf(p, "[%c%c]", c[i], c[i] - 32);
                else *p++ = c[i];
            }
            *p = 0;
        }
        dbus_uint32_t as_name = 0;
        dbus_message_iter_open_container_(&globs, DBUS_TYPE_STRUCT, NULL, &glob);
        dbus_message_iter_append_basic_(&glob, DBUS_TYPE_UINT32, &as_name);
        dbus_message_iter_append_basic_(&glob, DBUS_TYPE_STRING, &text);
        dbus_message_iter_close_container_(&globs, &glob);
        c += n;
        while (*c == ' ') c++;
    }
    dbus_message_iter_close_container_(&one, &globs);
    dbus_message_iter_close_container_(list, &one);
}

static void put_filters(DBusMessageIter *to, const void *with) {
    DBusMessageIter list;
    char name[64];
    const char *kinds = strchr(with, '|');
    snprintf(name, sizeof name, "%.*s", kinds ? (int)(kinds - (const char *)with) : 0, (const char *)with);
    kinds = kinds ? kinds + 1 : with;
    dbus_message_iter_open_container_(to, DBUS_TYPE_ARRAY, "(sa(us))", &list);
    put_filter(&list, name, kinds);
    put_filter(&list, "All files", "*");
    dbus_message_iter_close_container_(to, &list);
}

static int hex(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

// The path in a link to a file of this computer, or null.
static char *path_in(const char *link) {
    if (strncmp(link, "file://", 7) != 0) return NULL;
    link = strchr(link + 7, '/');
    char *path = link ? malloc(strlen(link) + 1) : NULL, *p = path;
    if (!path) return NULL;
    for (; *link; link++) {
        int a = *link == '%' ? hex(link[1]) : -1, b = a >= 0 ? hex(link[2]) : -1;
        if (b >= 0 && (a | b)) { *p++ = (char)(a << 4 | b); link += 2; } else *p++ = *link;
    }
    *p = 0;
    return path;
}

// The first file in what came back. The answer is a number, 0 for a choice, and then a list of names with values.
static char *chosen(DBusMessage *m, dbus_uint32_t *code) {
    DBusMessageIter all, list, entry, value, links;
    *code = 2;
    if (!dbus_message_iter_init_(m, &all) || dbus_message_iter_get_arg_type_(&all) != DBUS_TYPE_UINT32) return NULL;
    dbus_message_iter_get_basic_(&all, code);
    if (*code != 0 || !dbus_message_iter_next_(&all) || dbus_message_iter_get_arg_type_(&all) != DBUS_TYPE_ARRAY) return NULL;
    for (dbus_message_iter_recurse_(&all, &list); dbus_message_iter_get_arg_type_(&list) == DBUS_TYPE_DICT_ENTRY; dbus_message_iter_next_(&list)) {
        const char *name = NULL, *link = NULL;
        dbus_message_iter_recurse_(&list, &entry);
        if (dbus_message_iter_get_arg_type_(&entry) != DBUS_TYPE_STRING) continue;
        dbus_message_iter_get_basic_(&entry, &name);
        if (strcmp(name, "uris") != 0 || !dbus_message_iter_next_(&entry) || dbus_message_iter_get_arg_type_(&entry) != DBUS_TYPE_VARIANT) continue;
        dbus_message_iter_recurse_(&entry, &value);
        if (dbus_message_iter_get_arg_type_(&value) != DBUS_TYPE_ARRAY) continue;
        dbus_message_iter_recurse_(&value, &links);
        if (dbus_message_iter_get_arg_type_(&links) != DBUS_TYPE_STRING) continue;
        dbus_message_iter_get_basic_(&links, &link);
        return path_in(link);
    }
    return NULL;
}

static const char *const none = "This desktop has no window for picking files. Type the path instead.";

static void ask(Session *s, const Want *want, Result *r) {
    DBusConnection *bus = bus_load() ? dbus_bus_get_private_(DBUS_BUS_SESSION, NULL) : NULL;
    if (!bus) { result_fail(r, BQL_ERROR, none); return; }
    dbus_connection_set_exit_on_disconnect_(bus, 0);

    // The answer can come before the call returns, so its place is made up here and listened to first.
    static _Atomic unsigned turn;
    char token[48], place[256], rule[400], *p = place + sprintf(place, PLACE "/request/");
    snprintf(token, sizeof token, "bloodql%d_%u", (int)getpid(), ++turn);
    for (const char *c = dbus_bus_get_unique_name_(bus); c && *c && p < place + 150; c++) if (*c != ':') *p++ = *c == '.' ? '_' : *c;
    snprintf(p, 60, "/%s", token);
    snprintf(rule, sizeof rule, "type='signal',interface='" REQUEST "',member='Response'");
    dbus_bus_add_match_(bus, rule, NULL);
    dbus_connection_flush_(bus);

    bool save = !strcmp(want->what, "save");
    DBusMessage *call = dbus_message_new_method_call_(PORTAL, PLACE, "org.freedesktop.portal.FileChooser", save ? "SaveFile" : "OpenFile");
    if (!call) abort();
    DBusMessageIter all, options;
    const char *parent = "";
    dbus_message_iter_init_append_(call, &all);
    dbus_message_iter_append_basic_(&all, DBUS_TYPE_STRING, &parent);
    dbus_message_iter_append_basic_(&all, DBUS_TYPE_STRING, &want->title);
    dbus_message_iter_open_container_(&all, DBUS_TYPE_ARRAY, "{sv}", &options);
    option(&options, "handle_token", "s", put_text, token);
    if (*want->label) option(&options, "accept_label", "s", put_text, want->label);
    if (!strcmp(want->what, "folder")) option(&options, "directory", "b", put_yes, NULL);
    if (*want->folder) option(&options, "current_folder", "ay", put_path, want->folder);
    if (save && *want->name) option(&options, "current_name", "s", put_text, want->name);
    if (*want->kinds && *want->kinds != '.') option(&options, "filters", "a(sa(us))", put_filters, want->kinds);
    dbus_message_iter_close_container_(&all, &options);

    DBusMessage *back = dbus_connection_send_with_reply_and_block_(bus, call, 20000, NULL);
    dbus_message_unref_(call);
    const char *given = NULL;
    if (!back || !dbus_message_get_args_(back, NULL, DBUS_TYPE_OBJECT_PATH, &given, DBUS_TYPE_INVALID)) {
        if (back) dbus_message_unref_(back);
        result_fail(r, BQL_ERROR, none);
        goto end;
    }
    // A portal from before 2016 makes up a place of its own.
    snprintf(place, sizeof place, "%s", given);
    dbus_message_unref_(back);

    bool told = false;
    while (!told) {
        if (stopped(s)) {
            DBusMessage *shut = dbus_message_new_method_call_(PORTAL, place, REQUEST, "Close");
            if (shut) { dbus_connection_send_(bus, shut, NULL); dbus_connection_flush_(bus); dbus_message_unref_(shut); }
            picked(r, NULL);
            break;
        }
        if (!dbus_connection_read_write_(bus, 200)) { result_fail(r, BQL_ERROR, "The window for picking files went away."); break; }
        for (DBusMessage *m; !told && (m = pop_message(bus)); dbus_message_unref_(m)) {
            const char *from = dbus_message_get_path_(m);
            if (!dbus_message_is_signal_(m, REQUEST, "Response") || !from || strcmp(from, place) != 0) continue;
            dbus_uint32_t code;
            char *path = chosen(m, &code);
            // 1 is that the person left it, and 2 that it ended in some other way.
            if (code == 2) result_fail(r, BQL_ERROR, none); else picked(r, path);
            free(path);
            told = true;
        }
    }
end:
    dbus_connection_close_(bus);
    dbus_connection_unref_(bus);
}
#endif

static bool pick_open(Session *s, Result *r) { (void)r; s->conn = s; return true; }
static void pick_close(Session *s) { s->conn = NULL; }
// `ask` looks for it several times a second.
static void pick_cancel(Session *s) { (void)s; }

static void pick_run(Session *s, Request *q, Result *r) {
    const Statement *st = &q->list[0];
    const char *v[5];
    for (uint32_t i = 0; i < 5; i++) v[i] = or_none(i < st->params ? st->values[i] : NULL);
    Want want = { st->sql, v[0], v[1], v[2], v[3], v[4] };
    char home[4200];
    if (!strncmp(want.folder, "~", 1) && (!want.folder[1] || want.folder[1] == '/') && getenv("HOME")) {
        snprintf(home, sizeof home, "%s%s", getenv("HOME"), want.folder + 1);
        want.folder = home;
    }
    ask(s, &want, r);
}

const Engine pick_engine = { .open = pick_open, .run = pick_run, .close = pick_close, .cancel = pick_cancel };
