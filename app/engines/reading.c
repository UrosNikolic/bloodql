// A read only transaction protects tables. It does not stop a query from writing a file on the server,
// starting a program there, or calling another server. Statements that would do so are not sent at all.
// A person can still run them, after the same question that every change gets.
#include "alike.h"
#include "engine.h"
#include "reading.h"

#include <ctype.h>
#include <string.h>
#include <strings.h>

// Names that end in a star stand for everything that begins like them.
static const char *const POSTGRES[] = { "lo_*", "dblink*", "pg_read_*", "pg_ls_*", "pg_logdir_ls", "pg_stat_file", "pg_file_*", "query_to_xml*",
    "pg_terminate_backend", "pg_cancel_backend", "pg_reload_conf", "pg_rotate_logfile", "pg_promote", "pg_switch_wal", "pg_switch_xlog",
    "pg_create_*", "pg_drop_*", "pg_backup_*", "pg_start_backup", "pg_stop_backup", "pg_logical_emit_message", "http*",
    // These run a text as SQL, so what it says is never looked at here.
    "ts_stat", "ts_rewrite", "crosstab*", "connectby*", "xpath_table", "table_to_xml*", "schema_to_xml*", "database_to_xml*", "cursor_to_xml*",
    // These do something for everybody, inside a read only transaction as well.
    "pg_notify", "pg_logical_slot_get_*", "pg_replication_origin_*", "pg_replication_slot_advance", "pg_stat_reset*", "pg_wal_replay_*", "pg_xlog_replay_*",
    "pg_log_*", "pg_sync_*", "pg_import_*", "pg_restore_*", "pg_clear_*", "pg_set_*", "brin_summarize_*", "brin_desummarize_*", "gin_clean_pending_list", NULL };
static const char *const CLICKHOUSE[] = { "url*", "file", "filecluster", "remote", "remotesecure", "s3*", "gcs*", "azureblob*", "hdfs*",
    "executable", "mysql", "postgresql", "odbc", "jdbc", "mongodb", "redis", "sqlite", "arrowflight", "ytsaurus", "prometheus*",
    "iceberg*", "deltalake*", "hudi*", "paimon*", "catboostevaluate", NULL };
// These hand SQL over to the database behind a catalog, where Trino no longer watches over it.
static const char *const TRINO[] = { "query", "raw_query", "procedure", "execute", NULL };
// These write a log or a file, change the engine for everybody, or run a text that nobody has looked at.
static const char *const DUCKDB[] = { "enable_logging", "disable_logging", "truncate_duckdb_logs", "write_log", "checkpoint", "force_checkpoint", "enable_profiling",
    "disable_profiling", "register_external_resource*", "create_external_resource", "destroy_external_resource", "deregister_external_resource",
    "add_grammar_extension", "remove_grammar_extension", "query", "json_execute_serialized_sql", "nextval", "setval", "http_*", "postgres_*", "mysql_*", "sqlite_*",
    "shell*", "cron*", NULL };
static const char *const MYSQL[] = { "load_file", "sys_exec", "sys_eval", NULL };
// A lock would stay in the session of an agent after its answer, and make others wait.
static const char *const AGENTS[] = { "pg_advisory_*", "pg_try_advisory_*", "get_lock", NULL };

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

// SQL Server also takes the wide spaces of Unicode for a space, and every sign of money for a number. A word ends
// before both. Gives how many bytes the letter at `p` has when it is one of them.
static size_t wide(const char *p, unsigned *c) {
    const unsigned char *b = (const unsigned char *)p;
    if ((b[0] & 0xE0) == 0xC0 && (b[1] & 0xC0) == 0x80) { *c = (b[0] & 0x1Fu) << 6 | (b[1] & 0x3Fu); return 2; }
    if ((b[0] & 0xF0) == 0xE0 && (b[1] & 0xC0) == 0x80 && (b[2] & 0xC0) == 0x80) { *c = (b[0] & 0x0Fu) << 12 | (b[1] & 0x3Fu) << 6 | (b[2] & 0x3Fu); return 3; }
    return 0;
}

static size_t parts(const char *p, bool *space) {
    unsigned c;
    size_t n = wide(p, &c);
    *space = false;
    if (!n) return 0;
    *space = c == 0x85 || c == 0x2028 || c == 0x2029 || c == 0xA0 || c == 0x1680 || c == 0x180E || (c >= 0x2000 && c <= 0x200B) || c == 0x202F || c == 0x205F || c == 0x3000 || c == 0xFEFF;
    bool money = (c >= 0xA2 && c <= 0xA5) || c == 0x9F2 || c == 0x9F3 || c == 0xE3F || c == 0x17DB || (c >= 0x20A0 && c <= 0x20CF) ||
        c == 0xFDFC || c == 0xFE69 || c == 0xFF04 || c == 0xFFE0 || c == 0xFFE1 || c == 0xFFE5 || c == 0xFFE6;
    return *space || money ? n : 0;
}

const char *over_space(const char *p, char engine) {
    bool space;
    for (;;) {
        size_t sign = engine == 't' ? parts(p, &space) : 0;
        if (sign && space) p += sign;
        else if (isspace((unsigned char)*p) || (engine == 't' && *p > 0 && *p < ' ')) p++;
        else if ((p[0] == '-' && p[1] == '-' && (engine != 'm' || !p[2] || isspace((unsigned char)p[2]) || iscntrl((unsigned char)p[2]))) || (*p == '#' && (engine == 'm' || engine == 'c')))
            // Only in these two does a carriage return alone end the line.
            while (*p && *p != '\n' && ((engine != 't' && engine != 'p') || *p != '\r')) p++;
        else if (engine == 'm' && p[0] == '/' && p[1] == '*' && (p[2] == '!' || (p[2] == 'M' && p[3] == '!'))) {
            // MySQL runs what stands in these.
            p += p[2] == '!' ? 3 : 4;
            while (isdigit((unsigned char)*p)) p++;
        } else if (engine == 'm' && p[0] == '*' && p[1] == '/') p += 2;
        else if (p[0] == '/' && p[1] == '*') {
            // Comments inside comments count, except in MySQL, SQLite and Trino.
            int deep = 1;
            for (p += 2; *p && deep; ) {
                if (p[0] == '*' && p[1] == '/') { deep--; p += 2; }
                else if (engine != 'm' && engine != 's' && engine != 'r' && p[0] == '/' && p[1] == '*') { deep++; p += 2; }
                else p++;
            }
        } else return p;
    }
}

// MySQL runs what stands behind /*! only from the version on that is named there. With a quote or another comment inside,
// what follows would be read in two ways.
bool two_ways(const char *sql) {
    for (const char *p = sql; (p = strstr(p, "/*")); p += 2) {
        if (p[2] != '!' && !(p[2] == 'M' && p[3] == '!')) continue;
        const char *from = p + 3, *end = strstr(from, "*/");
        size_t n = end ? (size_t)(end - from) : strlen(from);
        for (size_t i = 0; i < n; i++) if (strchr("'\"`#", from[i]) || (from[i] == '-' && from[i + 1] == '-') || (from[i] == '/' && from[i + 1] == '*')) return true;
    }
    return false;
}

// Where a text or a name in quotes ends. Two quotes in a row are one, and are simply read as two texts.
const char *over_quote(const char *p, bool slashes) {
    char q = *p++;
    while (*p && *p != q) p += slashes && *p == '\\' && p[1] ? 2 : 1;
    return *p ? p + 1 : p;
}

// A closing bracket inside a SQL Server name is written twice.
const char *over_brackets(const char *p) {
    for (p++; *p; p++) {
        if (*p != ']') continue;
        if (p[1] != ']') return p + 1;
        p++;
    }
    return p;
}

static const char *over_word(const char *p) {
    bool space;
    while (inner(*p) || *p == '@' || *p == '#') { if (parts(p, &space)) break; p++; }
    return p;
}

static const char *over_digits(const char *p) { while (isdigit((unsigned char)*p)) p++; return p; }

// SQL Server 2019 to 2025 end a comment behind two dashes only with the end of a line that ASCII knows. In case another one
// also ends it with those of Unicode, a comment that has one of them is a riddle.
static bool doubtful(const char *p, const char *end) {
    bool dashes = false;
    for (unsigned c; p < end; p++) {
        if (p[0] == '-' && p[1] == '-') dashes = true;
        else if (*p == '\n' || *p == '\r') dashes = false;
        else if (dashes && wide(p, &c) && (c == 0x85 || c == 0x2028 || c == 0x2029)) return true;
    }
    return false;
}

bool tsql_next(const char **at, Piece *out) {
    bool space;
    const char *p = over_space(*at, 't');
    *out = (Piece){ .from = p, .len = 1, .kind = *p };
    if (doubtful(*at, p)) { *out = (Piece){ .from = p, .kind = '?' }; *at = p; return true; }
    if (!*p) { *at = p; return false; }
    size_t sign = parts(p, &space);
    if (sign) { out->kind = '$'; p += sign; }
    else if (*p == '\'' || *p == '"' || *p == '[') {
        char quote = *p;
        out->kind = quote == '\'' ? 's' : 'n';
        if (quote == '[') p = over_brackets(p); else do p = over_quote(p, false); while (*p == quote);
        out->from++;
        out->len = p > out->from ? (size_t)(p - out->from) - 1 : 0;
    } else if (p[0] == '0' && (p[1] | 32) == 'x') {
        out->kind = '0';
        for (p += 2; isxdigit((unsigned char)*p); ) p++;
    } else if (isdigit((unsigned char)*p) || (*p == '.' && isdigit((unsigned char)p[1]))) {
        out->kind = '0';
        p = over_digits(p);
        if (*p == '.') p = over_digits(p + 1);
        if ((*p | 32) == 'e') {
            const char *power = p + 1 + (p[1] == '+' || p[1] == '-'), *end = over_word(p);
            size_t n = (size_t)(end - p);
            if (isdigit((unsigned char)*power)) p = over_digits(power);
            // `then 1else` is two pieces. Whatever else stands right behind, such as 1einto, is a riddle.
            else if (n > 1 ? (n != 4 || strncasecmp(p, "else", 4)) && (n != 3 || strncasecmp(p, "end", 3)) : power > p + 1) out->kind = '?';
            else if (n == 1) p++;
        }
    } else if (inner(*p) && *p != '$') { out->kind = 'w'; p = over_word(p); }
    else if (*p == '@' || *p == '#') { out->kind = 'w'; p = over_word(p); }
    else p++;
    if (out->kind != 's' && out->kind != 'n') out->len = (size_t)(p - out->from);
    *at = p;
    return true;
}

bool piece_is(const Piece *one, const char *word) { return one->kind == 'w' && one->len == strlen(word) && !strncasecmp(one->from, word, one->len); }
bool piece_in(const Piece *one, const char *const *list) { return one->kind == 'w' && named(one->from, one->len, list); }

// How SQL Server compares names, which goes by its collation. Letters with an accent, of double width or in a circle can be the
// plain ones, letters it does not know count for nothing, and neither do spaces at the end.
size_t tsql_plain(const char *name, size_t n, char *out, size_t room) {
    size_t at = 0;
    for (const char *p = name, *end = name + n; p < end && at + 3 < room;) {
        unsigned c;
        size_t more = (unsigned char)*p < 0x80 ? 0 : wide(p, &c);
        if ((unsigned char)*p < 0x80) out[at++] = *p;
        if (!more || p + more > end) { p++; continue; }
        size_t from = 0, to = sizeof ALIKE / sizeof *ALIKE;
        while (from < to) { size_t half = (from + to) / 2; if (ALIKE[half].code < c) from = half + 1; else to = half; }
        if (from < sizeof ALIKE / sizeof *ALIKE && ALIKE[from].code == c) for (int i = 0; i < 2 && ALIKE[from].as[i]; i++) out[at++] = ALIKE[from].as[i];
        p += more;
    }
    while (at && out[at - 1] == ' ') at--;
    out[at] = 0;
    return at;
}

// Whether a T-SQL statement can start with this word. Whatever else comes first in a batch is the name of a procedure, which runs
// without EXEC there.
bool starts_tsql(const char *p, size_t n) {
    static const char *const starts[] = { "add", "alter", "backup", "begin", "break", "bulk", "checkpoint", "close", "continue", "create", "dbcc", "deallocate",
        "declare", "delete", "deny", "disable", "drop", "enable", "end", "exec", "execute", "fetch", "get", "goto", "grant", "if", "insert", "kill", "merge",
        "move", "open", "print", "raiserror", "readtext", "receive", "reconfigure", "restore", "return", "revert", "revoke", "select", "send", "set",
        "setuser", "shutdown", "throw", "truncate", "update", "updatetext", "use", "waitfor", "while", "with", "writetext", NULL };
    return named(p, n, starts);
}

// Whether BEGIN with this behind it opens a transaction, and not a block.
bool begins_work(const Piece *behind) {
    static const char *const kinds[] = { "tran", "transaction", "distributed", NULL };
    return piece_in(behind, kinds);
}

// SQL Server has no read-only transactions. A batch can start another statement without
// a semicolon, and SELECT INTO creates a table. Check the words even inside a CTE. When only the plan is asked for nothing
// runs, but the server still calls whatever is outside to learn its columns. `ours` is what BloodQL asks by itself.
const char *tsql_refuses(const char *sql, bool planned, bool ours) {
    static const char *const starts[] = { "select", "with", NULL };
    // Without brackets none of these can be a name, except for the locks at the end.
    static const char *const changes[] = {
        "add", "alter", "backup", "begin", "break", "bulk", "checkpoint", "close", "commit", "continue", "create", "dbcc", "deallocate",
        "declare", "delete", "deny", "drop", "dump", "exec", "execute", "goto", "grant", "if", "insert", "into", "kill", "load", "merge",
        "open", "openxml", "print", "raiserror", "readtext", "reconfigure", "restore", "return", "revert", "revoke", "rollback", "save",
        "set", "setuser", "shutdown", "truncate", "update", "updatetext", "use", "waitfor", "while", "writetext",
        "updlock", "xlock", "tablockx", NULL
    };
    static const char *const files[] = { "openrowset", "openquery", "opendatasource", "fn_get_audit_file*", "fn_xe_file_target_read_file",
        "fn_trace_gettable", "fn_dump_dblog*", "fn_xe_telemetry_blob_target_read_file", "dm_os_enumerate_filesystem", "dm_os_file_exists",
        "ai_generate_embeddings", NULL };
    // This one reads another statement, and calls what is outside in it.
    static const char *const describes[] = { "dm_exec_describe_first_result_set*", NULL };
    static const char *const sources[] = { "from", "join", "apply", "oj", NULL }, *const outside[] = { "select", "where", "group", "having", "order", NULL };
    static const char *const planning[] = { "showplan_xml", "showplan_all", "showplan_text", "noexec", NULL };
    static const char *const inside[] = { "value", "query", "exist", "nodes", NULL };
    static const char *const escapes[] = { "fn", "d", "t", "ts", "guid", "oj", NULL };
    static const char *const no = "Only a SELECT or a WITH that reads rows can run here. Run changes separately with permission.";
    static const char *const far = "Only reading is allowed here, and this can change something or reach files, programs or other servers.";
    const char *p = sql;
    Piece one, then, before = { .from = "", .kind = ';' };
    bool first = true, selected = false, source = false, named_before = false;
    // Whether this is the part behind FROM, one bit for every open bracket.
    uint64_t within = 0;
    int dots = 0, deep = 0;
    while (tsql_next(&p, &one)) {
        if (one.kind == ';') {
            if (first || planned) { before = one; continue; }
            while (tsql_next(&p, &one)) if (one.kind != ';') return no;
            break;
        }
        if (one.kind == '(') { if (++deep > 60) return no; within = within << 1 | (within & 1); }
        else if (one.kind == ')' && deep) { deep--; within >>= 1; }
        else if (piece_in(&one, sources)) within |= 1;
        else if (piece_in(&one, outside)) within &= ~(uint64_t)1;
        if (first && one.kind == '(') continue;
        if (first && !planned && !piece_in(&one, starts)) return no;
        first = false;
        if (one.kind == '?') return no;
        const char *ahead = p;
        tsql_next(&ahead, &then);
        // {call ...} runs a procedure.
        if (one.kind == '{' && !piece_in(&then, escapes)) return no;
        // What a text says that is run cannot be told.
        if (planned && (piece_is(&one, "exec") || piece_is(&one, "execute")) && then.kind == '(') return far;
        // The server opens the file already to plan this.
        if (planned && piece_is(&one, "bulk") && piece_is(&then, "insert")) return far;
        // What is planned cannot end the planning.
        if (planned && (piece_is(&before, "set") || before.kind == ',') && piece_in(&one, planning)) return no;
        bool name = one.kind == 'w' || one.kind == 'n';
        if (name && then.kind == '(') {
            char plain[80];
            size_t n = tsql_plain(one.from, one.len, plain, sizeof plain);
            if (named(plain, n, files) || (!ours && named(plain, n, describes))) return far;
        }
        if (!planned && piece_in(&one, changes)) {
            bool join = piece_is(&one, "merge") && (piece_is(&then, "join") || piece_is(&then, "union"));
            bool hint = piece_is(&one, "use") && (before.kind == '(' || before.kind == ',') && (piece_is(&then, "hint") || piece_is(&then, "plan"));
            if (!join && !hint) return no;
        }
        if (!planned && (piece_is(&one, "enable") || piece_is(&one, "disable")) && piece_is(&then, "trigger")) return no;
        if (!planned && piece_is(&one, "send") && piece_is(&then, "on")) return no;
        if (!planned && piece_is(&one, "receive") && !(before.kind == '.' && named_before)) return no;
        if (!planned && piece_is(&one, "conversation")) {
            if (piece_is(&before, "move") || piece_is(&before, "get")) return no;
            // Behind a CASE it can still be the name of the column.
            if (piece_is(&before, "end") && then.kind && then.kind != ',' && then.kind != ')' && !piece_is(&then, "from")) return no;
        }
        if (!planned && piece_is(&one, "value") && piece_is(&before, "next")) return no;
        if (piece_is(&one, "select")) selected = true;
        // A table with four names is on another server.
        if (one.kind == '.') dots++;
        else if (name) {
            if (before.kind != '.') { dots = 0; source = planned || piece_in(&before, sources) || ((before.kind == ',' || before.kind == '(') && (within & 1)); }
            else if (source && dots >= 3 && !(then.kind == '(' && piece_in(&one, inside))) return far;
        }
        named_before = name;
        before = one;
    }
    return selected || planned ? NULL : no;
}

// `engine` is p for PostgreSQL, m for MySQL, t for SQL Server and c for ClickHouse. NULL when the statement only reads. `slashes` says that a
// backslash keeps the quote behind it from ending a text, and `in_double` the same for double quotes in MySQL.
const char *reaches_out(const char *sql, char engine, bool slashes, bool in_double, bool agent) {
    if (engine == 't') return tsql_refuses(sql, false, false);
    static const char *const no = "Only reading is allowed here, and this can change something or reach files, programs or other servers.";
    const char *const *list = engine == 'p' ? POSTGRES : engine == 'm' ? MYSQL : engine == 'r' ? TRINO : engine == 'd' ? DUCKDB : CLICKHOUSE;
    if (engine == 'm' && two_ways(sql)) return no;
    bool first = true;
    for (const char *p = over_space(sql, engine); *p; p = over_space(p, engine)) {
        const char *from = p;
        size_t n = 0;
        if (*p == '\'' || (*p == '"' && engine == 'm')) {
            p = over_quote(p, *from == '"' ? in_double : slashes);
            first = false;
            // With ANSI quotes this is a name.
            if (*from == '"' && p > from + 1 && *over_space(p, engine) == '(' && (named(from + 1, (size_t)(p - from) - 2, list) || (agent && named(from + 1, (size_t)(p - from) - 2, AGENTS)))) return no;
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
            if (engine == 'p' || engine == 'd') {
                if (n == 1 && (*from == 'e' || *from == 'E') && *p == '\'') { p = over_quote(p, true); first = false; continue; }
                if (n == 1 && (*from == 'u' || *from == 'U') && p[0] == '&' && p[1] == '"') return no;
                if (engine == 'p' && first && ((n == 4 && (strncasecmp(from, "copy", 4) == 0 || strncasecmp(from, "call", 4) == 0 || strncasecmp(from, "load", 4) == 0)) || (n == 2 && strncasecmp(from, "do", 2) == 0))) return no;
            }
        } else {
            // A number such as 1e5 is no name.
            if (isdigit((unsigned char)*p)) while (inner(*p)) p++; else p++;
            if (*from != '(') first = false;
            continue;
        }
        first = false;
        if (*over_space(p, engine) == '(' && (named(from, n, list) || (agent && named(from, n, AGENTS)))) return no;
    }
    return NULL;
}

// SQLite keeps nobody from changing its settings while only reading is allowed, and some of them change the file. It does
// that already while it prepares the statement, and behind EXPLAIN as well.
const char *pragma_refuses(const char *sql, bool agent) {
    static const char *const tells[] = { "table_list", "table_info", "table_xinfo", "foreign_key_list", "foreign_key_check", "index_list",
        "index_info", "index_xinfo", "quick_check", "integrity_check", NULL };
    static const char *const does[] = { "wal_checkpoint", "optimize", "incremental_vacuum", NULL };
    // These belong to the session and leave the file alone, so a person may set them.
    static const char *const mine[] = { "foreign_keys", "defer_foreign_keys", "case_sensitive_like", "recursive_triggers", "reverse_unordered_selects",
        "automatic_index", "cache_size", "cache_spill", "mmap_size", "temp_store", "busy_timeout", "threads", "analysis_limit", NULL };
    static const char *const before[] = { "explain", "query", "plan", NULL };
    const char *p = over_space(sql, 's'), *from;
    size_t n;
    while (*p == ';') p = over_space(p + 1, 's');
    do {
        for (from = p; inner(*p); ) p++;
        n = (size_t)(p - from);
        p = over_space(p, 's');
    } while (named(from, n, before));
    if (n != 6 || strncasecmp(from, "pragma", 6)) return NULL;
    static const char *const no = "Only reading is allowed here, and this changes a setting of SQLite.";
    for (int part = 0; part < 2; part++) {
        bool quoted = *p == '"' || *p == '`' || *p == '\'';
        from = p + quoted;
        if (quoted) p = over_quote(p, false);
        else if (*p == '[') { from++; p += strcspn(p, "]"); if (!*p) return no; p++; quoted = true; }
        else while (inner(*p)) p++;
        n = p > from ? (size_t)(p - from) - quoted : 0;
        p = over_space(p, 's');
        if (*p != '.') break;
        p = over_space(p + 1, 's');
    }
    if (named(from, n, tells)) return NULL;
    if (!*p || *p == ';') return named(from, n, does) ? no : NULL;
    return !agent && named(from, n, mine) ? NULL : no;
}

bool controls(const char *sql, char engine) {
    static const char *const words[] = { "begin", "commit", "end", "rollback", "abort", "savepoint", "release", "start", NULL };
    if (engine == 't') {
        // BEGIN and END alone stand around a block here.
        static const char *const ends[] = { "commit", "rollback", "save", NULL };
        Piece one;
        const char *at = sql;
        while (tsql_next(&at, &one) && one.kind == ';') {}
        return piece_in(&one, ends) || (piece_is(&one, "begin") && tsql_next(&at, &one) && begins_work(&one));
    }
    const char *p = over_space(sql, engine);
    size_t n = 0;
    while (inner(p[n])) n++;
    if (!named(p, n, words)) return false;
    if (n != 5 || strncasecmp(p, "start", 5) != 0) return true;
    p = over_space(p + n, engine);
    return strncasecmp(p, "transaction", 11) == 0;
}
