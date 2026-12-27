// The session and its result buffers belong to the C worker. Blood makes
// every driver call. Load the manager only on the first ODBC connection.
#include "engine.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
static HMODULE manager;
#define lookup(name) GetProcAddress(manager, name)
#else
#include <dlfcn.h>
static void *manager;
#define lookup(name) dlsym(manager, name)
#endif

static pthread_once_t once = PTHREAD_ONCE_INIT;
static bool ready;
static void load_manager(void) {
#ifdef _WIN32
    manager = LoadLibraryW(L"odbc32.dll");
#elif defined(__APPLE__)
    manager = dlopen("libodbc.2.dylib", RTLD_NOW | RTLD_LOCAL);
#else
    manager = dlopen("libodbc.so.2", RTLD_NOW | RTLD_LOCAL);
#endif
    if (!manager) return;
    const char *names[] = { "SQLAllocHandle", "SQLFreeHandle", "SQLSetEnvAttr", "SQLSetConnectAttr",
        "SQLConnect", "SQLDisconnect", "SQLCancel", "SQLExecDirect", "SQLNumResultCols",
        "SQLDescribeCol", "SQLFetch", "SQLGetData", "SQLGetDiagRec" };
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) if (!lookup(names[i])) return;
    ready = true;
}

uint64_t bql_odbc_symbol(const char *name) { return (uintptr_t)lookup(name); }

typedef struct { uint64_t env, dbc, active; } Connection;
typedef struct { Session *session; Result *result; uint64_t limit; } Context;

// Focused Blood tests that never open a connection omit the callback.
#ifdef __APPLE__
#define BQL_OPTIONAL __attribute__((weak_import))
#else
#define BQL_OPTIONAL __attribute__((weak))
#endif
extern uint64_t bql_odbc_dispatch(uint32_t, uintptr_t, uint64_t *, uint64_t *,
    const char *, size_t, const char *, size_t, const char *, size_t) BQL_OPTIONAL;

void bql_odbc_active(Context *ctx, uint64_t stmt) {
    Session *s = ctx->session;
    pthread_mutex_lock(&s->lock);
    ((Connection *)s->conn)->active = stmt;
    pthread_mutex_unlock(&s->lock);
}

void bql_odbc_columns(Context *ctx, uint32_t n) { result_columns(ctx->result, n); }

void bql_odbc_column(Context *ctx, uint32_t i, const uint8_t *name, size_t len, int16_t type) {
    Result *r = ctx->result;
    r->names[i] = copy_bytes(name, len);
    const char *kind = "varchar";
    switch (type) {
        case -6: case 4: case 5: kind = "integer"; break;
        case -5: kind = "bigint"; break;
        case 2: case 3: kind = "decimal"; break;
        case 6: case 7: case 8: kind = "float"; break;
        case 91: kind = "date"; break;
        case 92: kind = "time"; break;
        case 93: kind = "timestamp"; break;
    }
    r->types[i] = copy_text(kind);
}

void bql_odbc_value(Context *ctx, const char *data, size_t len, uint32_t missing) {
    result_value(ctx->result, data, len, missing != 0);
}

uint32_t bql_odbc_stop(Context *ctx) {
    Result *r = ctx->result;
    pthread_mutex_lock(&ctx->session->lock);
    bool cancelled = ctx->session->cancelled;
    pthread_mutex_unlock(&ctx->session->lock);
    if (cancelled) { result_fail(r, BQL_CANCELLED, "The query was stopped."); return 1; }
    if (ctx->limit && r->rows >= ctx->limit) r->truncated = true;
    return r->truncated;
}

void bql_odbc_failure(Context *ctx, const uint8_t *state, size_t n) {
    Result *r = ctx->result;
    if (n == 5 && state[0]) {
        free(r->code);
        r->code = copy_bytes(state, n);
    }
    if (r->code && !strcmp(r->code, "22001")) {
        result_fail(r, BQL_ERROR, "An ODBC value is too long. Select a shorter value.");
        return;
    }
    char message[180];
    snprintf(message, sizeof message, "ODBC failed (%s). Check the data source, credentials and SQL.", r->code ? r->code : "no SQLSTATE");
    result_fail(r, r->code && !strncmp(r->code, "08", 2) ? BQL_LOST : BQL_ERROR, message);
}

static bool connect_dsn(Session *s, Result *r) {
    pthread_once(&once, load_manager);
    if (!ready || !bql_odbc_dispatch) {
        result_fail(r, BQL_ERROR, "Install the 64-bit ODBC driver manager and configure a Teradata data source.");
        return false;
    }
    const char *user = strchr(s->target, '\n');
    if (!user || user == s->target || user - s->target > 32) { result_fail(r, BQL_ERROR, "Choose an ODBC data source."); return false; }
    // Some managers look up the DSN as a C string even with a length.
    char dsn[33] = {0};
    memcpy(dsn, s->target, user - s->target);
    Connection *c = calloc(1, sizeof *c);
    if (!c) abort();
    Context ctx = { s, r, 0 };
    if (!bql_odbc_dispatch(1, (uintptr_t)&ctx, &c->env, &c->dbc, dsn, user - s->target,
                           user + 1, strlen(user + 1), s->password, strlen(s->password))) {
        free(c);
        if (!r->status) result_fail(r, BQL_ERROR, "Cannot start ODBC. Check the driver and data source.");
        return false;
    }
    pthread_mutex_lock(&s->lock);
    s->conn = c;
    pthread_mutex_unlock(&s->lock);
    return true;
}

static void disconnect(Session *s) {
    pthread_mutex_lock(&s->lock);
    Connection *c = s->conn;
    s->conn = NULL;
    pthread_mutex_unlock(&s->lock);
    bql_odbc_dispatch(4, 0, &c->env, &c->dbc, "", 0, "", 0, "", 0);
    free(c);
}

static void cancel(Session *s) {
    Connection *c = s->conn;
    uint64_t unused = 0, other = 0;
    if (c->active) bql_odbc_dispatch(3, c->active, &unused, &other, "", 0, "", 0, "", 0);
}

// A deliberately narrow first version. Refuse SELECT INTO even on managers
// that treat the read-only attribute as advisory. Permissions belong on the server.
static bool has_into(const char *sql) {
    while (*sql) {
        if (!isalnum((unsigned char)*sql) && *sql != '_') { sql++; continue; }
        const char *word = sql;
        while (isalnum((unsigned char)*sql) || *sql == '_') sql++;
        if (sql - word == 4 && !strncasecmp(word, "into", 4)) return true;
    }
    return false;
}

static void run(Session *s, Request *q, Result *r) {
    Connection *c = s->conn;
    Context ctx = { s, r, q->max_rows };
    const char *sql = q->list[0].sql;
    while (isspace((unsigned char)*sql)) sql++;
    size_t len = strlen(sql);
    while (len && isspace((unsigned char)sql[len-1])) len--;
    if (len && sql[len-1] == ';') len--;
    if (q->statements != 1 || q->list[0].params || !(q->flags & BQL_READ_ONLY) ||
        len < 7 || strncasecmp(sql, "select", 6) || !isspace((unsigned char)sql[6]) || memchr(sql, ';', len) || has_into(sql)) {
        result_fail(r, BQL_ERROR, "Run one SELECT without parameters on this ODBC connection.");
        return;
    }
    if (!bql_odbc_dispatch(2, (uintptr_t)&ctx, &c->env, &c->dbc, sql, len, "", 0, "", 0) && !r->status)
        result_fail(r, BQL_ERROR, "ODBC could not read the result. Check the query.");
}

const Engine odbc_engine = { .open = connect_dsn, .run = run, .close = disconnect, .cancel = cancel,
    .cut = cancel, .speaks = 'o', .title = "Teradata" };
