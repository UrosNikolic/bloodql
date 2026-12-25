// A read only transaction protects tables. It does not stop a query from writing a file on the server,
// starting a program there, or calling another server. Statements that would do so are not sent at all.
// A person can still run them, after the same question that every change gets.
#include "engine.h"
#include "reading.h"

#include <ctype.h>
#include <string.h>
#include <strings.h>

// Names that end in a star stand for everything that begins like them.
static const char *const POSTGRES[] = { "lo_*", "dblink*", "pg_read_*", "pg_ls_*", "pg_stat_file", "pg_file_*", "query_to_xml*",
    "pg_terminate_backend", "pg_cancel_backend", "pg_reload_conf", "pg_rotate_logfile", "pg_promote", "pg_switch_wal",
    "pg_create_*", "pg_drop_*", "pg_backup_*", "pg_logical_emit_message", "http*", NULL };
static const char *const CLICKHOUSE[] = { "url*", "file", "filecluster", "remote", "remotesecure", "s3*", "gcs*", "azureblob*", "hdfs*",
    "executable", "mysql", "postgresql", "odbc", "jdbc", "mongodb", "redis", "sqlite", "arrowflight", "ytsaurus", "prometheus*",
    "iceberg*", "deltalake*", "hudi*", "paimon*", "catboostevaluate", NULL };
static const char *const MYSQL[] = { "load_file", NULL };

bool named(const char *p, size_t n, const char *const *list) {
    for (; *list; list++) {
        size_t all = strlen(*list);
        bool open = (*list)[all - 1] == '*';
        if (open) all--;
        if ((open ? n >= all : n == all) && strncasecmp(p, *list, all) == 0) return true;
    }
    return false;
}

bool letter(char c) { return isalpha((unsigned char)c) || c == '_' || (unsigned char)c >= 128; }
bool inner(char c) { return letter(c) || isdigit((unsigned char)c) || c == '$'; }

const char *over_space(const char *p, char engine) {
    for (;;) {
        if (isspace((unsigned char)*p)) p++;
        else if ((p[0] == '-' && p[1] == '-' && (engine != 'm' || !p[2] || isspace((unsigned char)p[2]))) || (*p == '#' && engine != 'p'))
            while (*p && *p != '\n') p++;
        else if (engine == 'm' && p[0] == '/' && p[1] == '*' && (p[2] == '!' || (p[2] == 'M' && p[3] == '!'))) {
            // MySQL runs what stands in these.
            p += p[2] == '!' ? 3 : 4;
            while (isdigit((unsigned char)*p)) p++;
        } else if (engine == 'm' && p[0] == '*' && p[1] == '/') p += 2;
        else if (p[0] == '/' && p[1] == '*') {
            // Comments inside comments count, except in MySQL.
            int deep = 1;
            for (p += 2; *p && deep; ) {
                if (p[0] == '*' && p[1] == '/') { deep--; p += 2; }
                else if (engine != 'm' && p[0] == '/' && p[1] == '*') { deep++; p += 2; }
                else p++;
            }
        } else return p;
    }
}

// Where a text or a name in quotes ends. Two quotes in a row are one, and are simply read as two texts.
const char *over_quote(const char *p, bool slashes) {
    char q = *p++;
    while (*p && *p != q) p += slashes && *p == '\\' && p[1] ? 2 : 1;
    return *p ? p + 1 : p;
}

// `engine` is p for PostgreSQL, m for MySQL and c for ClickHouse. NULL when the statement only reads. `slashes` says that a
// backslash keeps the quote behind it from ending a text, and `in_double` the same for double quotes in MySQL.
const char *reaches_out(const char *sql, char engine, bool slashes, bool in_double) {
    static const char *const no = "Only reading is allowed here, and this can reach files, programs or other servers.";
    const char *const *list = engine == 'p' ? POSTGRES : engine == 'm' ? MYSQL : CLICKHOUSE;
    bool first = true;
    for (const char *p = over_space(sql, engine); *p; p = over_space(p, engine)) {
        const char *from = p;
        size_t n = 0;
        if (*p == '\'' || (*p == '"' && engine == 'm')) {
            p = over_quote(p, *from == '"' ? in_double : slashes);
            first = false;
            // With ANSI quotes this is a name.
            if (*from == '"' && p > from + 1 && *over_space(p, engine) == '(' && named(from + 1, (size_t)(p - from) - 2, list)) return no;
            continue;
        }
        if (*p == '"' || (*p == '`' && engine != 'p')) {
            p = over_quote(p, engine == 'c');
            from++;
            n = p > from ? (size_t)(p - from) - 1 : 0;
            // Spelled with codes instead of letters, the name of a function could be any of them.
            if (engine == 'c' && memchr(from, '\\', n) && *over_space(p, engine) == '(') return no;
        } else if (*p == '$' && engine != 'm') {
            const char *mark = p + 1;
            while (letter(*mark) || isdigit((unsigned char)*mark)) mark++;
            if (*mark == '$' && !isdigit((unsigned char)p[1])) {
                size_t wide = (size_t)(mark - p) + 1;
                const char *end = mark + 1;
                while (*end && strncmp(end, p, wide) != 0) end++;
                p = *end ? end + wide : end;
            } else p++;
            first = false;
            continue;
        } else if (letter(*p)) {
            while (inner(*p)) p++;
            n = (size_t)(p - from);
            if (engine == 'p') {
                if (n == 1 && (*from == 'e' || *from == 'E') && *p == '\'') { p = over_quote(p, true); first = false; continue; }
                if (n == 1 && (*from == 'u' || *from == 'U') && p[0] == '&' && p[1] == '"') return no;
                if (first && ((n == 4 && (strncasecmp(from, "copy", 4) == 0 || strncasecmp(from, "call", 4) == 0 || strncasecmp(from, "load", 4) == 0)) || (n == 2 && strncasecmp(from, "do", 2) == 0))) return no;
            }
        } else {
            // A number such as 1e5 is no name.
            if (isdigit((unsigned char)*p)) while (inner(*p)) p++; else p++;
            if (*from != '(') first = false;
            continue;
        }
        first = false;
        if (*over_space(p, engine) == '(' && named(from, n, list)) return no;
    }
    return NULL;
}

bool controls(const char *sql, char engine) {
    static const char *const words[] = { "begin", "commit", "end", "rollback", "abort", "savepoint", "release", "start", NULL };
    const char *p = over_space(sql, engine);
    size_t n = 0;
    while (inner(p[n])) n++;
    if (!named(p, n, words)) return false;
    if (n != 5 || strncasecmp(p, "start", 5) != 0) return true;
    p = over_space(p + n, engine);
    return strncasecmp(p, "transaction", 11) == 0;
}
