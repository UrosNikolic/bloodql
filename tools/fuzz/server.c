// Plays a server that says anything it likes, for tools/fuzz.py. With RECORD it talks to a real one and keeps what that said.
#include "engine.h"
#include "wire.h"
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
void result_drop(Result *r);
Result *result_new(void);
static const unsigned char *at, *end;
static FILE *record;
bool __real_wire_open(Wire *, Session *, const char *, Result *);
bool __wrap_wire_open(Wire *w, Session *s, const char *port, Result *r) { if (record) return __real_wire_open(w, s, port, r); w->fd = open("/dev/zero", O_RDWR); w->data = malloc(1); return true; }
bool __real_wire_encrypt(Wire *, Session *, Result *);
bool __wrap_wire_encrypt(Wire *w, Session *s, Result *r) { return record ? __real_wire_encrypt(w, s, r) : true; }
bool __real_wire_encrypt_tds(Wire *, Session *, Result *, BIO *, const char *);
bool __wrap_wire_encrypt_tds(Wire *w, Session *s, Result *r, BIO *b, const char *p) { if (record) return __real_wire_encrypt_tds(w, s, r, b, p); (void)b; return true; }
bool __real_wire_encrypt_strict(Wire *, Session *, Result *, const char *);
bool __wrap_wire_encrypt_strict(Wire *w, Session *s, Result *r, const char *p) { return record ? __real_wire_encrypt_strict(w, s, r, p) : true; }
bool __real_wire_send(Wire *, const void *, size_t);
bool __wrap_wire_send(Wire *w, const void *d, size_t n) { return record ? __real_wire_send(w, d, n) : true; }
size_t __real_wire_some(Wire *, void *, size_t);
size_t __wrap_wire_some(Wire *w, void *out, size_t room) {
    if (record) { size_t n = __real_wire_some(w, out, room); fwrite(out, 1, n, record); return n; }
    size_t n = (size_t)(end - at); if (n > room) n = room; memcpy(out, at, n); at += n; return n;
}
bool __real_wire_exactly(Wire *, void *, size_t);
bool __wrap_wire_exactly(Wire *w, void *out, size_t n) {
    if (record) { bool ok = __real_wire_exactly(w, out, n); if (ok) fwrite(out, 1, n, record); return ok; }
    if ((size_t)(end - at) < n) { at = end; return false; } memcpy(out, at, n); at += n; return true;
}
bool __real_wire_gone(Wire *);
bool __wrap_wire_gone(Wire *w) { return record ? __real_wire_gone(w) : false; }
int __real_SSL_read_ex(SSL *, void *, size_t, size_t *);
int __wrap_SSL_read_ex(SSL *s, void *out, size_t room, size_t *got) {
    if (record) { int ok = __real_SSL_read_ex(s, out, room, got); if (ok == 1) fwrite(out, 1, *got, record); return ok; }
    size_t n = (size_t)(end - at); if (n > room) n = room; memcpy(out, at, n); at += n; *got = n; return n ? 1 : 0;
}
int __real_SSL_write_ex(SSL *, const void *, size_t, size_t *);
int __wrap_SSL_write_ex(SSL *s, const void *d, size_t n, size_t *sent) { if (record) return __real_SSL_write_ex(s, d, n, sent); *sent = n; return 1; }
int __real_SSL_pending(const SSL *);
int __wrap_SSL_pending(const SSL *s) { return record ? __real_SSL_pending(s) : 1; }
int __real_SSL_get_error(const SSL *, int);
int __wrap_SSL_get_error(const SSL *s, int r) { return record ? __real_SSL_get_error(s, r) : SSL_ERROR_ZERO_RETURN; }
int LLVMFuzzerTestOneInput(const unsigned char *d, size_t n) {
    const char *kind = getenv("FUZZ"), *target = getenv("TARGET"), *password = getenv("PASSWORD"), *sql = getenv("SQL"), *path = getenv("RECORD");
    at = d;
    end = d + n;
    if (path && !record) record = fopen(path, "wb");
    Session *s = calloc(1, sizeof *s);
    s->engine = !strcmp(kind, "sqlserver") ? &sqlserver_engine : !strcmp(kind, "clickhouse") ? &clickhouse_engine : &mysql_engine;
    s->target = strdup(target ? target : !strcmp(kind, "sqlserver") ? "host='127.0.0.1' port='1' user='a' dbname='b' sslmode='require'" : "host='127.0.0.1' port='1' user='a' dbname='b' sslmode='disable'");
    s->password = strdup(password ? password : "x");
    s->secret = strdup("");
    s->ssh = strdup("");
    s->ssh_key = strdup("");
    pthread_mutex_init(&s->lock, NULL);
    pthread_cond_init(&s->wake, NULL);
    Result *r = result_new();
    bool ok = s->engine->open(s, r);
    // Once as reading and once as a change, which go different ways.
    for (int i = 0; ok && i < 2 && s->conn; i++) {
        result_drop(r);
        r = result_new();
        Statement st = { .sql = sql ? sql : i ? "insert into a values (1)" : "select 1", .expected = -1 };
        Request q = { .statements = 1, .list = &st, .flags = i ? 0 : BQL_READ_ONLY };
        s->engine->run(s, &q, r);
        if (r->status == BQL_LOST) break;
    }
    if (record && r->status == BQL_LOST) fprintf(stderr, "%s\n", r->error ? r->error : "lost");
    if (s->conn) s->engine->close(s);
    result_drop(r);
    free(s->target); free(s->password); free(s->secret); free(s->ssh); free(s->ssh_key); free(s->papers); free(s->moved_host); free(s->moved_port); free(s->said.data);
    free(s);
    if (record) { fclose(record); _exit(0); }
    return 0;
}
