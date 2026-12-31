// Links into the app. A Mac hands them to the program that already runs, through its delegate, so they wait here
// until the window asks. Other systems start the program with the link as its argument.
#include "engine.h"
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { MOST_WAITING = 8, MOST_LONG = 4096 };

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static char *waiting[MOST_WAITING];
static size_t count;

// Of many links at once only the first few matter to anybody.
static void keep(const char *text) {
    size_t len = strlen(text);
    if (len > MOST_LONG) len = MOST_LONG;
    char *own = malloc(len + 1);
    if (!own) return;
    memcpy(own, text, len);
    own[len] = 0;
    pthread_mutex_lock(&lock);
    bool room = count < MOST_WAITING;
    if (room) waiting[count++] = own;
    pthread_mutex_unlock(&lock);
    if (room) session_wake(); else free(own);
}

// The next link, or 0 when there is none.
int64_t bql_link_next(uint8_t *out, size_t cap) {
    pthread_mutex_lock(&lock);
    char *first = count ? waiting[0] : NULL;
    size_t len = first ? strlen(first) : 0;
    if (first && len <= cap) {
        memcpy(out, first, len);
        free(first);
        count--;
        memmove(waiting, waiting + 1, count * sizeof *waiting);
    }
    pthread_mutex_unlock(&lock);
    return (int64_t)len;
}

#ifdef __APPLE__
#include <objc/message.h>
#include <objc/runtime.h>

// The path as a person would type it. A Mac gives the accents of a name as letters of their own, and then one file would have two paths.
char *mac_path(void *file, bool new) {
    id url = file;
    id text = ((id (*)(id, SEL))objc_msgSend)(((id (*)(id, SEL))objc_msgSend)(url, sel_registerName("path")), sel_registerName("precomposedStringWithCanonicalMapping"));
    const char *typed = text ? ((const char *(*)(id, SEL))objc_msgSend)(text, sel_registerName("UTF8String")) : NULL;
    // Some disks of other systems know the file only by the letters it was given with.
    if (typed && (new || access(typed, F_OK) == 0)) return strdup(typed);
    const char *given = ((const char *(*)(id, SEL))objc_msgSend)(url, sel_registerName("fileSystemRepresentation"));
    return given ? strdup(given) : NULL;
}

static void opened(id self, SEL name, id app, id urls) {
    (void)self, (void)name, (void)app;
    unsigned long n = ((unsigned long (*)(id, SEL))objc_msgSend)(urls, sel_registerName("count"));
    for (unsigned long i = 0; i < n; i++) {
        id url = ((id (*)(id, SEL, unsigned long))objc_msgSend)(urls, sel_registerName("objectAtIndex:"), i);
        if (((BOOL (*)(id, SEL))objc_msgSend)(url, sel_registerName("isFileURL"))) {
            char *path = mac_path(url, false);
            if (path) keep(path);
            free(path);
            continue;
        }
        id text = ((id (*)(id, SEL))objc_msgSend)(url, sel_registerName("absoluteString"));
        const char *plain = text ? ((const char *(*)(id, SEL))objc_msgSend)(text, sel_registerName("UTF8String")) : NULL;
        if (plain) keep(plain);
    }
}

// Before the app has begun, so the link it was started with arrives as well.
void bql_links_hear(void) {
    Class to = objc_getClass("UiAppDelegate");
    if (to) class_addMethod(to, sel_registerName("application:openURLs:"), (IMP)opened, "v@:@@");
}
#else
void bql_links_hear(void) { (void)keep; }
#endif
