// Finds DuckDB on this computer. The one that BloodQL fetched comes first, since it is the version that was tried with it.
#include "duck.h"

#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define DEFINE(out, name, in) out (*name) in;
DUCK(DEFINE)
DUCK_MAYBE(DEFINE)

#ifdef __APPLE__
static const char NAME[] = "libduckdb.dylib";
static const char *const PLACES[] = { "/opt/homebrew/lib/libduckdb.dylib", "/usr/local/lib/libduckdb.dylib", "libduckdb.dylib" };
#else
static const char NAME[] = "libduckdb.so";
static const char *const PLACES[] = { "libduckdb.so", "/usr/local/lib/libduckdb.so" };
#endif

static pthread_mutex_t loading = PTHREAD_MUTEX_INITIALIZER;
static bool loaded;
// The folder where BloodQL keeps what it fetched.
static char ours[1024];

static bool take(const char *path) {
    void *library = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!library) return false;
    bool all = true;
#define FIND(out, name, in) if (all) all = (*(void **)&name = dlsym(library, #name)) != NULL;
    DUCK(FIND)
#define TRY(out, name, in) *(void **)&name = dlsym(library, #name);
    DUCK_MAYBE(TRY)
    // A library that is too old for this is left alone, and the next place may have a better one.
    if (!all) dlclose(library);
    return all;
}

static bool load(void) {
    pthread_mutex_lock(&loading);
    char path[1100];
    if (!loaded && *ours) {
        snprintf(path, sizeof path, "%s/%s", ours, NAME);
        loaded = access(path, R_OK) == 0 && take(path);
    }
    for (size_t i = 0; !loaded && i < sizeof PLACES / sizeof *PLACES; i++) loaded = take(PLACES[i]);
    pthread_mutex_unlock(&loading);
    return loaded;
}

bool duck_library(Result *r) {
    if (load()) return true;
    result_fail(r, BQL_LOST, "DuckDB files need the DuckDB engine, which is not on this computer yet.");
    // The window has a button for this one.
    free(r->code);
    r->code = copy_text("engine");
    free(r->hint);
    r->hint = copy_text("It comes with one click when a person opens the file in BloodQL, or with `bloodql get duckdb` in a terminal.");
    return false;
}

// Where fetched engines lie. The app says it once, before the first file is opened.
void bql_duck_home(const uint8_t *text, uint64_t len) {
    if (len >= sizeof ours) return;
    pthread_mutex_lock(&loading);
    memcpy(ours, text, len);
    ours[len] = 0;
    pthread_mutex_unlock(&loading);
}

// The version of the engine, once it is there.
int64_t bql_duck_version(uint8_t *out, uint64_t cap) {
    if (!load()) return 0;
    const char *version = duckdb_library_version();
    size_t n = strlen(version);
    if (n <= cap) memcpy(out, version, n);
    return (int64_t)n;
}
