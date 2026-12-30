#include "backup.h"
#include "load.h"
#include "pack.h"
#include "begin.h"
#include "engine.h"
#include "papers.h"
#include "since.h"
#include "tunnel.h"

#include <libpq-fe.h>
#include <netdb.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    PGcancelConn *cancel;
    Tunnel *tunnel;
    // It waits for notifications, so there is no statement to stop.
    bool hears;
} Extra;

// The value of one setting in a connection text, or `otherwise`.
static char *setting(const char *target, const char *name, const char *otherwise) {
    PQconninfoOption *all = PQconninfoParse(target, NULL);
    char *out = NULL;
    for (PQconninfoOption *o = all; o && o->keyword; o++) {
        if (strcmp(o->keyword, name) == 0 && o->val && *o->val) out = copy_text(o->val);
    }
    PQconninfoFree(all);
    return out ? out : copy_text(otherwise);
}

// The library compares the name of a root certificate without a look at whether there is one, when a server hangs
// up in the middle of the encrypted greeting. That ended the whole app. An empty name means none everywhere.
__attribute__((constructor)) static void name_no_certificate(void) { setenv("PGSSLROOTCERT", "", 0); }

// `raise notice`, warnings, and what `verbose` tells, while the statement still runs.
static void notice(void *arg, const PGresult *res) {
    const char *level = PQresultErrorField(res, PG_DIAG_SEVERITY_NONLOCALIZED), *text = PQresultErrorField(res, PG_DIAG_MESSAGE_PRIMARY);
    const char *more = PQresultErrorField(res, PG_DIAG_MESSAGE_DETAIL), *hint = PQresultErrorField(res, PG_DIAG_MESSAGE_HINT);
    if (!text) return;
    size_t n = strlen(text) + (more ? strlen(more) : 0) + (hint ? strlen(hint) : 0) + 3;
    char *all = malloc(n);
    if (!all) abort();
    snprintf(all, n, "%s%s%s%s%s", text, more ? "\n" : "", more ? more : "", hint ? "\n" : "", hint ? hint : "");
    // Before 9.6 a server only sends the word in its own language. The code of a warning begins with 01 in every one.
    const char *code = PQresultErrorField(res, PG_DIAG_SQLSTATE), *word = level ? level : PQresultErrorField(res, PG_DIAG_SEVERITY);
    bool warning = level ? !strcmp(level, "WARNING") : code && !strncmp(code, "01", 2);
    session_note(arg, warning ? 'w' : word && !strncmp(word, "DEBUG", 5) ? 'd' : 'i', all);
    free(all);
}

// Where `host` is, with `name` once for each address. The library then goes there and expects that name on the certificate.
static bool addresses(const char *host, const char *port, const char *name, char **names, char **places, Result *r) {
    struct addrinfo want = { .ai_socktype = SOCK_STREAM }, *list = NULL;
    int bad = getaddrinfo(host, port, &want, &list);
    if (bad) {
        char why[600];
        snprintf(why, sizeof why, "Could not find the server %s. %s.", host, gai_strerror(bad));
        result_fail(r, BQL_LOST, why);
        return false;
    }
    Buf n = { 0 }, p = { 0 };
    for (struct addrinfo *a = list; a; a = a->ai_next) {
        char text[100];
        if (getnameinfo(a->ai_addr, a->ai_addrlen, text, sizeof text, NULL, 0, NI_NUMERICHOST) != 0) continue;
        if (n.len) { buf_say(&n, ","); buf_say(&p, ","); }
        buf_say(&n, name);
        buf_say(&p, text);
    }
    freeaddrinfo(list);
    buf_add(&n, "", 1);
    buf_add(&p, "", 1);
    *names = n.data;
    *places = p.data;
    return true;
}

// The number of the reason why a certificate was refused, or 0 when it was something else. Ours is in the message since
// patches/postgres, and two reasons the library words by itself.
static long certificate_refused(const char *message) {
    const char *at = strstr(message, "certificate verify failed (");
    if (at) return strtol(strchr(at, '(') + 1, NULL, 10);
    if (strstr(message, "certificate verify failed:")) return X509_V_ERR_UNABLE_TO_GET_ISSUER_CERT_LOCALLY;
    return strstr(message, "does not match host name") ? X509_V_ERR_HOSTNAME_MISMATCH : 0;
}

static bool pg_open(Session *s, Result *r) {
    if (!papers_there(s, r)) return false;
    Tunnel *tunnel = NULL;
    char local[8] = "";
    if (tunnel_wanted(s)) {
        char *host = setting(s->target, "host", "localhost"), *port = setting(s->target, "port", "5432");
        if (*host == '/' && !strstr(host, "/.s.PGSQL.")) {
            // The folder is what people know. The name of the socket in it comes from the port.
            size_t n = strlen(host) + strlen(port) + 12;
            char *path = malloc(n);
            if (!path) abort();
            snprintf(path, n, "%s%s.s.PGSQL.%s", host, host[strlen(host) - 1] == '/' ? "" : "/", port);
            free(host);
            host = path;
        }
        tunnel = tunnel_open(s, host, port, r);
        free(host);
        free(port);
        if (!tunnel) return false;
        snprintf(local, sizeof local, "%d", tunnel_port(tunnel));
    }
    char *names = NULL, *places = NULL, *key = setting(s->target, "sslkey", ""), *opens = copy_text("");
    if (s->server_name && !tunnel) {
        char *host = setting(s->target, "host", "localhost"), *port = setting(s->target, "port", "5432");
        bool found = *host == '/' || addresses(host, port, s->server_name, &names, &places, r);
        free(host);
        free(port);
        if (!found) { free(key); free(opens); return false; }
    }
    if (*key) {
        char why[500];
        free(opens);
        opens = secret_of(s, s->key_password, "#key");
        if (!key_opens(key, opens, why, sizeof why)) {
            result_fail(r, BQL_LOST, why);
            r->code = copy_text("key");
            free(names); free(places); free(key);
            secret_wipe(opens);
            tunnel_close(tunnel);
            return false;
        }
    }
    free(key);
    // Values given later win, so a connection text cannot turn off what BloodQL relies on.
    // What comes before it is only used when the text does not say it. A silent server is given up after ten seconds.
    const char *keys[] = { "connect_timeout", "dbname", "password", "client_encoding", "application_name", "fallback_application_name",
                           "keepalives_idle", "keepalives_interval", "keepalives_count", "tcp_user_timeout",
                           "sslpassword", "host", "hostaddr", tunnel ? "port" : NULL, NULL };
    const char *values[] = { "10", s->target, s->password && *s->password ? s->password : NULL, "UTF8", "BloodQL", "BloodQL",
                             "30", "10", "3", "30000",
                             *opens ? opens : NULL, tunnel ? s->server_name : names, tunnel ? "127.0.0.1" : places, local, NULL };
    PGconn *c = PQconnectdbParams(keys, values, 1);
    free(names);
    free(places);
    secret_wipe(opens);
    bool greeted = c && PQstatus(c) == CONNECTION_OK;
    if (greeted) {
        PQsetNoticeReceiver(c, notice, s);
        // Dates and decimals must come back the same way whatever the server's own settings are.
        // The connection can already be gone again after this.
        // One digit more gives the very same number since version 12. Before that it takes all three.
#define SAME_WORDS "SET datestyle = 'ISO, YMD'; SET intervalstyle = 'postgres'; SET bytea_output = 'hex'; SET extra_float_digits = "
        PQclear(PQexec(c, PQserverVersion(c) < 120000 ? SAME_WORDS "3" : SAME_WORDS "1"));
    }
    if (!c || PQstatus(c) != CONNECTION_OK) {
        const char *said = c ? PQerrorMessage(c) : "Out of memory.";
        char words[600];
        long refused = certificate_refused(said);
        if (refused) papers_say(refused, s->server_name ? s->server_name : c ? PQhost(c) : NULL, words, sizeof words);
        result_fail(r, BQL_LOST, refused ? words : said);
        if (refused) { free(r->code); r->code = copy_text("certificate"); }
        else if (c && PQconnectionNeedsPassword(c)) r->code = copy_text("password");
        else if (c && !greeted && PQconnectionUsedPassword(c)) r->code = copy_text("28P01");
        if (c) PQfinish(c);
        tunnel_close(tunnel);
        return false;
    }
    papers_keep(s, PQsslStruct(c, "OpenSSL"));
    Extra *e = calloc(1, sizeof *e);
    if (!e) abort();
    e->cancel = PQcancelCreate(c);
    e->tunnel = tunnel;
    pthread_mutex_lock(&s->lock);
    s->number = (uint32_t)PQbackendPID(c);
    s->conn = c;
    s->extra = e;
    pthread_mutex_unlock(&s->lock);
    return true;
}

static void pg_close(Session *s) {
    pthread_mutex_lock(&s->lock);
    Extra *e = s->extra;
    PGconn *c = s->conn;
    s->extra = NULL;
    s->conn = NULL;
    pthread_mutex_unlock(&s->lock);
    if (e) PQcancelFinish(e->cancel);
    if (c) PQfinish(c);
    if (e) tunnel_close(e->tunnel);
    free(e);
}

void pg_reach(Session *s, Reach *to) {
    PGconn *c = s->conn;
    int v = PQserverVersion(c);
    to->major = v / 10000;
    // The smaller versions of one release all understand each other.
    snprintf(to->named, sizeof to->named, "%d.%d", to->major, v % 10000);
    // Every setting of this connection has a name in the environment, so the program gets the same one, tunnel and all.
    PQconninfoOption *all = PQconninfo(c);
    for (PQconninfoOption *o = all; o && o->keyword; o++) {
        if (!o->envvar || !o->val || !*o->val) continue;
        buf_say(&to->env, o->envvar);
        buf_add(&to->env, "=", 1);
        buf_add(&to->env, o->val, strlen(o->val) + 1);
    }
    // The passphrase of a client key has no name there, so the program reads it as a service that only it can see.
    char *key = setting(s->target, "sslkey", ""), *opens = *key ? secret_of(s, s->key_password, "#key") : copy_text("");
    if (*opens) {
        const char more[] = "PGSERVICE=bloodql\0PGSERVICEFILE=/dev/fd/3";
        buf_add(&to->env, more, sizeof more);
        buf_say(&to->options, "[bloodql]\nsslpassword=");
        buf_say(&to->options, opens);
        buf_add(&to->options, "\n", 2);
    }
    free(key);
    secret_wipe(opens);
    buf_add(&to->env, "", 1);
    PQconninfoFree(all);
}

static void pg_cancel(Session *s) {
    Extra *e = s->extra;
    // Listening stops by itself, and a cancel would only reach what comes after it.
    if (!e || !e->cancel || e->hears) return;
    PQcancelBlocking(e->cancel);
    PQcancelReset(e->cancel);
}

static void pg_cut(Session *s) {
    Extra *e = s->extra;
    if (s->conn && PQsocket(s->conn) >= 0) shutdown(PQsocket(s->conn), SHUT_RDWR);
    if (e) tunnel_dead(e->tunnel);
}

static void failure(Session *s, Result *r, const PGresult *res) {
    PGconn *c = s->conn;
    const char *message = res ? PQresultErrorField(res, PG_DIAG_MESSAGE_PRIMARY) : NULL;
    bool lost = PQstatus(c) != CONNECTION_OK;
    char *text = copy_text(message ? message : PQerrorMessage(c));
    const char *detail = res ? PQresultErrorField(res, PG_DIAG_MESSAGE_DETAIL) : NULL;
    if (detail) {
        size_t n = strlen(text) + strlen(detail) + 3;
        char *both = malloc(n);
        if (!both) abort();
        snprintf(both, n, "%s. %s", text, detail);
        free(text);
        text = both;
    }
    result_fail(r, lost ? BQL_LOST : BQL_ERROR, text);
    free(text);
    if (!res) return;
    const char *code = PQresultErrorField(res, PG_DIAG_SQLSTATE), *hint = PQresultErrorField(res, PG_DIAG_MESSAGE_HINT);
    const char *position = PQresultErrorField(res, PG_DIAG_STATEMENT_POSITION);
    free(r->code);
    free(r->hint);
    r->code = copy_text(code);
    r->hint = copy_text(hint);
    r->position = position ? (uint32_t)strtoul(position, NULL, 10) : 0;
}

// The common types by name, so most results need no second question to the server.
static const char *type_name(Oid oid) {
    switch (oid) {
    case 16: return "bool"; case 17: return "bytea"; case 18: return "char"; case 19: return "name"; case 20: return "int8";
    case 21: return "int2"; case 23: return "int4"; case 25: return "text"; case 26: return "oid"; case 114: return "json";
    case 142: return "xml"; case 600: return "point"; case 700: return "float4"; case 701: return "float8"; case 790: return "money";
    case 829: return "macaddr"; case 650: return "cidr"; case 869: return "inet"; case 1000: return "bool[]"; case 1182: return "date[]"; case 1115: return "timestamp[]"; case 1185: return "timestamptz[]";
    case 1021: return "float4[]"; case 1022: return "float8[]"; case 1001: return "bytea[]"; case 199: return "json[]"; case 1003: return "name[]";
    case 1014: return "char[]"; case 1183: return "time[]"; case 1187: return "interval[]"; case 1041: return "inet[]"; case 1005: return "int2[]";
    case 1007: return "int4[]"; case 1009: return "text[]"; case 1015: return "varchar[]"; case 1016: return "int8[]";
    case 1042: return "bpchar"; case 1043: return "varchar"; case 1082: return "date"; case 1083: return "time";
    case 1114: return "timestamp"; case 1184: return "timestamptz"; case 1186: return "interval"; case 1231: return "numeric[]";
    case 1266: return "timetz"; case 1560: return "bit"; case 1562: return "varbit"; case 1700: return "numeric"; case 2249: return "record";
    case 2278: return "void"; case 2950: return "uuid"; case 2951: return "uuid[]"; case 3614: return "tsvector"; case 3802: return "jsonb";
    case 3807: return "jsonb[]"; case 3904: return "int4range"; case 3908: return "tsrange"; case 3910: return "tstzrange";
    case 3912: return "daterange"; case 3926: return "int8range"; default: return "";
    }
}

static bool simple(Session *s, Result *r, const char *sql) {
    PGresult *res = PQexec(s->conn, sql);
    bool ok = PQresultStatus(res) == PGRES_COMMAND_OK;
    if (!ok && r) failure(s, r, res);
    PQclear(res);
    return ok;
}

static bool ask(Session *s, Request *q, const Statement *st, Result *r);

// Runs one statement and keeps its rows up to `max_rows`. A question of the app is asked in the words this server knows.
static bool one(Session *s, Request *q, const Statement *st, Result *r) {
    int version = PQserverVersion(s->conn);
    // What looks at the statements of others can have one of them inside, but never at its beginning.
    bool ours = q->flags & BQL_OURS || (q->flags & BQL_LOOKS && !strncmp(st->sql, "{{", 2));
    char *own = ours ? words_for(st->sql, version) : NULL;
    if (!own) return ask(s, q, st, r);
    bool ok = version >= PG_OLDEST;
    if (ok) {
        Statement said = *st;
        said.sql = own;
        ok = ask(s, q, &said, r);
    } else {
        char why[160];
        snprintf(why, sizeof why, "This server is PostgreSQL %d.%d. BloodQL shows what is inside from 9.4 on. Queries still run.", version / 10000, version / 100 % 100);
        result_fail(r, BQL_ERROR, why);
    }
    free(own);
    return ok;
}

static bool ask(Session *s, Request *q, const Statement *st, Result *r) {
    PGconn *c = s->conn;
    const char *plain = PQparameterStatus(c, "standard_conforming_strings");
    const char *no = q->flags & BQL_READ_ONLY ? reaches_out(st->sql, 'p', plain && !strcmp(plain, "off"), false, s->agent) : NULL;
    if (no) {
        result_fail(r, BQL_ERROR, no);
        free(r->code);
        r->code = copy_text("reading");
        return false;
    }
    if (!PQsendQueryParams(c, st->sql, (int)st->params, NULL, st->values, NULL, NULL, 0)) {
        failure(s, r, NULL);
        return false;
    }
    PQsetChunkedRowsMode(c, 500);
    bool ok = true, described = false, stopped = false, noisy = PQserverVersion(c) < 120000;
    r->affected = 0;
    for (PGresult *res; (res = PQgetResult(c)); PQclear(res)) {
        ExecStatusType status = PQresultStatus(res);
        if (status == PGRES_TUPLES_CHUNK || status == PGRES_TUPLES_OK || status == PGRES_SINGLE_TUPLE) {
            int columns = PQnfields(res), rows = PQntuples(res);
            if (!described) {
                result_columns(r, (uint32_t)columns);
                for (int i = 0; i < columns; i++) {
                    r->names[i] = copy_text(PQfname(res, i));
                    r->type_ids[i] = PQftype(res, i);
                    r->types[i] = copy_text(type_name(PQftype(res, i)));
                    int room = PQfmod(res, i) - 4, digits = room >> 16 & 0xffff, scale = room & 0x7ff;
                    if (r->flow && PQftype(res, i) == 1700 && room >= 0 && scale <= digits) {
                        // A file wants to know how large the numbers can be.
                        char sized[40];
                        snprintf(sized, sizeof sized, "numeric(%d,%d)", digits, scale);
                        free(r->types[i]);
                        r->types[i] = copy_text(sized);
                    }
                    r->table_ids[i] = PQftable(res, i);
                    r->table_columns[i] = (uint32_t)PQftablecol(res, i);
                }
                described = true;
            }
            for (int y = 0; y < rows && columns && !stopped; y++) {
                if ((q->max_rows && r->rows >= q->max_rows) || r->truncated) {
                    r->truncated = true;
                    stopped = true;
                    // Only reading may be cut short. Cancelling a change would undo it.
                    if (q->flags & BQL_READ_ONLY) {
                        pthread_mutex_lock(&s->lock);
                        pg_cancel(s);
                        pthread_mutex_unlock(&s->lock);
                    }
                    break;
                }
                for (int x = 0; x < columns && noisy; x++) {
                    int kind = PQgetisnull(res, y, x) ? 0 : decimals(PQftype(res, x));
                    if (kind) shorten(PQgetvalue(res, y, x), kind == 1);
                }
                for (int x = 0; x < columns; x++) result_value(r, PQgetvalue(res, y, x), noisy ? strlen(PQgetvalue(res, y, x)) : (size_t)PQgetlength(res, y, x), PQgetisnull(res, y, x));
            }
            if (status == PGRES_TUPLES_OK) r->affected = strtoull(PQcmdTuples(res), NULL, 10);
        } else if (status == PGRES_COMMAND_OK) {
            r->affected = strtoull(PQcmdTuples(res), NULL, 10);
        } else if (status == PGRES_COPY_IN) {
            PQputCopyEnd(c, "BloodQL does not run COPY FROM STDIN here");
        } else if (status == PGRES_COPY_OUT || status == PGRES_COPY_BOTH) {
            char *data;
            while (PQgetCopyData(c, &data, 0) > 0) PQfreemem(data);
        } else if (status != PGRES_EMPTY_QUERY) {
            if (!stopped) {
                failure(s, r, res);
                ok = false;
            }
        }
        if (PQcmdStatus(res)[0]) {
            free(r->command);
            r->command = copy_text(PQcmdStatus(res));
        }
    }
    return ok;
}

static void name_types(Session *s, Result *r) {
    for (uint32_t i = 0; i < r->columns; i++) {
        if (r->types[i][0]) continue;
        char oid[16];
        snprintf(oid, sizeof oid, "%u", r->type_ids[i]);
        const char *values[] = { oid };
        PGresult *res = PQexecParams(s->conn, "SELECT pg_catalog.format_type($1::oid, NULL)", 1, NULL, values, NULL, NULL, 0);
        if (PQntuples(res) == 1) {
            free(r->types[i]);
            r->types[i] = copy_text(PQgetvalue(res, 0, 0));
        }
        PQclear(res);
    }
}

// The server itself refuses every write inside this. The SELECT matters. Until a transaction has
// read something, SET TRANSACTION READ WRITE can still turn it back into a writing one.
static bool begin_read_only(Session *s, Result *r) {
    PGresult *res = PQexec(s->conn, "BEGIN READ ONLY; SELECT 1");
    bool ok = PQresultStatus(res) == PGRES_TUPLES_OK && PQtransactionStatus(s->conn) == PQTRANS_INTRANS;
    if (!ok) failure(s, r, res);
    PQclear(res);
    return ok;
}

// Runs a statement in the transaction that is open, or opens one. When it fails only it is undone.
static bool by_hand(Session *s, Request *q, const Statement *st, Result *r) {
    PGconn *c = s->conn;
    bool control = controls(st->sql, 'p'), ours = !control && PQtransactionStatus(c) == PQTRANS_IDLE;
    if (ours && !simple(s, r, "BEGIN")) return false;
    bool marked = !ours && PQtransactionStatus(c) == PQTRANS_INTRANS;
    if (marked && !simple(s, r, "SAVEPOINT bloodql")) return false;
    bool ok = one(s, q, st, r);
    if (PQstatus(c) != CONNECTION_OK) return ok;
    PGTransactionStatusType state = PQtransactionStatus(c);
    if (ours && !ok) simple(s, NULL, "ROLLBACK");
    else if (marked && state == PQTRANS_INERROR) simple(s, NULL, "ROLLBACK TO SAVEPOINT bloodql");
    // One of these may have taken the mark with it, or set another one after it.
    if (marked && !control && state != PQTRANS_IDLE) simple(s, NULL, "RELEASE SAVEPOINT bloodql");
    return ok;
}

// Begins, and notes the number of the transaction in the same round. By it the server can say later what became of it.
static bool begin_known(Session *s, Result *r) {
    PGresult *res = PQexec(s->conn, "BEGIN; SELECT txid_current()");
    bool ok = PQresultStatus(res) == PGRES_TUPLES_OK && PQntuples(res) == 1;
    if (ok) s->xid = strtoull(PQgetvalue(res, 0, 0), NULL, 10);
    PQclear(res);
    if (ok) return true;
    if (PQtransactionStatus(s->conn) != PQTRANS_IDLE) simple(s, NULL, "ROLLBACK");
    return simple(s, r, "BEGIN");
}

static void attempt(Session *s, Request *q, Result *r) {
    PGconn *c = s->conn;
    bool read = (q->flags & BQL_READ_ONLY) != 0;
    bool wrapped = (q->flags & (BQL_READ_ONLY | BQL_ALL_OR_NOTHING | BQL_TRIAL)) != 0;
    if (PQtransactionStatus(c) != PQTRANS_IDLE && !(q->flags & BQL_HAND)) {
        result_fail(r, BQL_ERROR, "A transaction is open here. Commit it or roll it back first.");
        return;
    }
    if (read ? !begin_read_only(s, r) : q->flags & BQL_ALL_OR_NOTHING ? !begin_known(s, r) : wrapped && !simple(s, r, "BEGIN")) return;
    if (!read) s->stage = 1;
    bool ok = true;
    uint32_t i = 0;
    for (; i < q->statements && ok; i++) {
        const Statement *st = &q->list[i];
        // Every statement gets a new transaction, so COMMIT, BEGIN or COMMIT AND CHAIN in one of
        // them cannot open a door for the next.
        if (read && i > 0) {
            if (PQtransactionStatus(c) != PQTRANS_IDLE) simple(s, NULL, "COMMIT");
            if (!begin_read_only(s, r)) {
                ok = false;
                break;
            }
        }
        ok = q->flags & BQL_HAND ? by_hand(s, q, st, r) : one(s, q, st, r);
        s->open = PQstatus(c) == CONNECTION_OK && PQtransactionStatus(c) != PQTRANS_IDLE && !wrapped;
        if (ok && st->expected >= 0 && r->affected != (uint64_t)st->expected) {
            char text[160];
            snprintf(text, sizeof text, "This would have changed %llu %s instead of %lld, so nothing was changed. The row may have been changed or deleted by someone else.",
                     (unsigned long long)r->affected, r->affected == 1 ? "row" : "rows", (long long)st->expected);
            result_fail(r, BQL_ERROR, text);
            free(r->code);
            r->code = copy_text("conflict");
            ok = false;
        }
        if (!ok) break;
        if (q->flags & BQL_EACH && i + 1 < q->statements) {
            if (r->columns) name_types(s, r);
            result_step(s, q, r, i);
        }
    }
    if (ok && r->columns) name_types(s, r);
    r->failed_at = ok ? 0 : i;
    if (PQstatus(c) != CONNECTION_OK) return;
    PGTransactionStatusType state = PQtransactionStatus(c);
    if (wrapped && state != PQTRANS_IDLE) {
        // What an agent set, such as a search path or a role, ends with its question.
        bool keep = ok && state == PQTRANS_INTRANS && !(q->flags & BQL_TRIAL) && !(read && s->agent && !s->starting);
        if (keep && !read) s->stage = 2;
        if (!simple(s, ok ? r : NULL, keep ? "COMMIT" : "ROLLBACK")) r->failed_at = i;
    }
}

// Waits for notifications and gives each one to the window as the channel, who sent it and the text, until it is stopped.
static void hear(Session *s, Result *r) {
    PGconn *c = s->conn;
    Extra *e = s->extra;
    pthread_mutex_lock(&s->lock);
    if (e) e->hears = true;
    pthread_mutex_unlock(&s->lock);
    for (;;) {
        for (PGnotify *n; (n = PQnotifies(c)); PQfreemem(n)) {
            Buf one = { 0 };
            char from[24];
            snprintf(from, sizeof from, "\x1f%d\x1f", n->be_pid);
            buf_say(&one, n->relname);
            buf_say(&one, from);
            buf_say(&one, n->extra ? n->extra : "");
            buf_add(&one, "", 1);
            session_note(s, 'n', one.data);
            free(one.data);
        }
        pthread_mutex_lock(&s->lock);
        bool stop = s->cancelled || s->closing;
        if (stop && e) e->hears = false;
        pthread_mutex_unlock(&s->lock);
        if (stop) { r->status = BQL_CANCELLED; return; }
        struct pollfd p = { .fd = PQsocket(c), .events = POLLIN };
        int got = poll(&p, 1, 200);
        if (got > 0 && !PQconsumeInput(c)) {
            pthread_mutex_lock(&s->lock);
            if (e) e->hears = false;
            pthread_mutex_unlock(&s->lock);
            failure(s, r, NULL);
            r->status = BQL_LOST;
            return;
        }
    }
}

static void pg_run(Session *s, Request *q, Result *r) {
    bool fresh = false;
    if (PQstatus(s->conn) != CONNECTION_OK) {
        pg_close(s);
        if (s->open) { result_undone(s, r); return; }
        if (!session_open(s, r)) return;
        fresh = true;
    }
    bool was = s->open;
    attempt(s, q, r);
    if (r->status == BQL_OK && q->flags & BQL_HEAR) hear(s, r);
    if (r->status != BQL_LOST) return;
    pg_close(s);
    if (was || q->flags & BQL_HAND) { result_undone(s, r); return; }
    // A server that restarted closes idle connections. Reading again is always safe, writing is not.
    if (fresh || s->cancelled || !(q->flags & BQL_READ_ONLY)) return;
    r->status = BQL_OK;
    if (session_open(s, r)) attempt(s, q, r);
}

// ---- rows from a file

// Takes the waiting rows over and says how many of them were not there before. What is there is changed by itself, so a
// file may leave out columns that a new row would need. Of rows with the same key the last one counts when it changes
// what is there, and the first one when nothing is changed.
static void pg_put_words(const Load *l, Buf *out) {
    bool put = l->there == THERE_PUT;
    buf_say(out, "WITH once AS (SELECT DISTINCT ON (");
    load_each(l, out, KEYS, ", ", "@");
    buf_say(out, ", CASE WHEN ");
    load_each(l, out, KEYS, " OR ", "@ IS NULL");
    buf_say(out, " THEN bloodql_n END) * FROM pg_temp.bloodql_rows ORDER BY ");
    load_each(l, out, KEYS, ", ", "@");
    buf_say(out, ", CASE WHEN ");
    load_each(l, out, KEYS, " OR ", "@ IS NULL");
    buf_say(out, put ? " THEN bloodql_n END, bloodql_n DESC)" : " THEN bloodql_n END, bloodql_n)");
    Buf set = { 0 };
    if (put && load_each(l, &set, OTHERS, ", ", "@ = bloodql_a.@")) {
        buf_say(out, ", changed AS (UPDATE ");
        buf_say(out, l->table);
        buf_say(out, " bloodql_b SET ");
        buf_add(out, set.data, set.len);
        buf_say(out, " FROM once bloodql_a WHERE ");
        load_each(l, out, KEYS, " AND ", "bloodql_b.@ = bloodql_a.@");
        buf_say(out, ")");
    }
    free(set.data);
    load_names(l, out, ", put AS (INSERT INTO ");
    buf_say(out, PQserverVersion(l->s->conn) < 100000 ? " SELECT " : " OVERRIDING SYSTEM VALUE SELECT ");
    load_each(l, out, EVERY, ", ", "@");
    // Every part of this sees the table as it was before.
    buf_say(out, " FROM once bloodql_a WHERE NOT EXISTS (SELECT 1 FROM ");
    buf_say(out, l->table);
    buf_say(out, " bloodql_b WHERE ");
    load_each(l, out, KEYS, " AND ", "bloodql_b.@ = bloodql_a.@");
    buf_say(out, ") ORDER BY bloodql_n RETURNING 1) SELECT count(*) FROM put");
    buf_add(out, "", 1);
}

// Values, rules and what a trigger says are about one row. Everything else is about all of them.
static bool pg_about_all(const char *code) { return !code || (strncmp(code, "22", 2) && strncmp(code, "23", 2) && strncmp(code, "P0", 2) && strncmp(code, "44", 2)); }

static bool pg_put(Session *s, Load *l, Result *r) {
    PGresult *res = PQexec(s->conn, l->own);
    bool ok = PQresultStatus(res) == PGRES_TUPLES_OK && PQntuples(res) == 1;
    if (ok) l->fresh += strtoull(PQgetvalue(res, 0, 0), NULL, 10);
    else {
        failure(s, r, res);
        l->fatal = pg_about_all(PQresultErrorField(res, PG_DIAG_SQLSTATE));
        const char *column = PQresultErrorField(res, PG_DIAG_COLUMN_NAME);
        if (column) {
            char said[200];
            snprintf(said, sizeof said, "column %s", column);
            free(r->hint);
            r->hint = copy_text(said);
        }
    }
    PQclear(res);
    return ok && simple(s, r, "TRUNCATE pg_temp.bloodql_rows");
}

static bool pg_load_begin(Session *s, Load *l, Result *r) {
    if (PQtransactionStatus(s->conn) != PQTRANS_IDLE) {
        result_fail(r, BQL_ERROR, "A transaction is open here. Commit it or roll it back first.");
        return false;
    }
    if (l->there) {
        // The rows wait beside the table, and each block of them goes over with one statement.
        const char *to = l->table;
        Buf wait = { 0 };
        load_waiting(l, &wait);
        buf_add(&wait, "", 1);
        l->table = wait.data;
        load_names(l, &l->other, "COPY ");
        l->table = to;
        free(wait.data);
    } else load_names(l, &l->other, "COPY ");
    buf_add(&l->other, " FROM STDIN", 12);
    if (!simple(s, r, "BEGIN")) return false;
    if (l->there) {
        Buf make = { 0 }, put = { 0 };
        load_make_waiting(l, &make);
        buf_say(&make, "; ALTER TABLE pg_temp.bloodql_rows ADD bloodql_n ");
        buf_say(&make, PQserverVersion(s->conn) < 100000 ? "bigserial" : "bigint GENERATED ALWAYS AS IDENTITY");
        buf_add(&make, "", 1);
        bool ok = simple(s, r, make.data);
        free(make.data);
        pg_put_words(l, &put);
        l->own = put.data;
        if (ok) return true;
    } else if (!*l->before || simple(s, r, l->before)) return true;
    simple(s, NULL, "ROLLBACK");
    free(l->own);
    return false;
}

static bool pg_load_send(Session *s, Load *l, Result *r) {
    PGconn *c = s->conn;
    l->fatal = true;
    if (!simple(s, r, "SAVEPOINT bloodql_load")) return false;
    PGresult *res = PQexec(c, l->other.data);
    bool ok = PQresultStatus(res) == PGRES_COPY_IN;
    if (!ok) failure(s, r, res);
    PQclear(res);
    if (ok) {
        size_t at = l->starts[l->from], end = l->starts[l->from + l->many];
        for (; ok && at < end; at += 1 << 20) ok = PQputCopyData(c, l->rows.data + at, (int)(end - at < 1 << 20 ? end - at : 1 << 20)) == 1;
        if (PQputCopyEnd(c, NULL) != 1) ok = false;
        while ((res = PQgetResult(c))) {
            if (PQresultStatus(res) != PGRES_COMMAND_OK) {
                failure(s, r, res);
                ok = false;
                const char *code = PQresultErrorField(res, PG_DIAG_SQLSTATE), *where = PQresultErrorField(res, PG_DIAG_CONTEXT), *column = PQresultErrorField(res, PG_DIAG_COLUMN_NAME);
                l->fatal = pg_about_all(code);
                const char *line = where ? strstr(where, ", line ") : NULL;
                if (line) {
                    l->fault = strtoll(line + 7, NULL, 10) - 1;
                    const char *named = strstr(line, ", column ");
                    char said[200];
                    if (!column && named) {
                        named += 9;
                        size_t n = strcspn(named, "\n");
                        const char *stop = memchr(named, ':', n);
                        snprintf(said, sizeof said, "column %.*s", (int)(stop ? stop - named : (ptrdiff_t)n), named);
                        free(r->hint);
                        r->hint = copy_text(said);
                    }
                }
                if (column) {
                    char said[200];
                    snprintf(said, sizeof said, "column %s", column);
                    free(r->hint);
                    r->hint = copy_text(said);
                }
            }
            PQclear(res);
        }
        if (!ok && r->status == BQL_OK) failure(s, r, NULL);
    }
    if (ok && (l->there == THERE_STAY || l->there == THERE_PUT)) ok = pg_put(s, l, r);
    if (PQstatus(c) != CONNECTION_OK) return false;
    if (!ok) simple(s, NULL, "ROLLBACK TO SAVEPOINT bloodql_load");
    return simple(s, ok ? r : NULL, "RELEASE SAVEPOINT bloodql_load") && ok;
}

static bool pg_load_end(Session *s, Load *l, Result *r, bool keep) {
    free(l->own);
    if (PQstatus(s->conn) != CONNECTION_OK) return false;
    return simple(s, keep ? r : NULL, keep ? "COMMIT" : "ROLLBACK") && keep;
}

// Statements go without values, so one of them may be several, as in a script that ends without a semicolon.
static bool pg_script_rows(Session *s, const char *data, size_t n, bool done, bool begin, Result *r) {
    PGconn *c = s->conn;
    if (begin) {
        PGresult *res = PQexec(c, data);
        bool ok = PQresultStatus(res) == PGRES_COPY_IN;
        if (!ok) failure(s, r, res);
        PQclear(res);
        return ok;
    }
    bool ok = true;
    for (size_t at = 0; ok && at < n; at += 1 << 20) ok = PQputCopyData(c, data + at, (int)(n - at < 1 << 20 ? n - at : 1 << 20)) == 1;
    if (ok && !done) return true;
    if (ok) ok = PQputCopyEnd(c, NULL) == 1;
    if (!ok) failure(s, r, NULL);
    for (PGresult *res; (res = PQgetResult(c)); PQclear(res)) if (PQresultStatus(res) != PGRES_COMMAND_OK) {
        failure(s, r, res);
        const char *where = PQresultErrorField(res, PG_DIAG_CONTEXT);
        if (where && r->error) {
            // Which of the rows it was stands only here.
            char *both = malloc(strlen(r->error) + strlen(where) + 4);
            if (!both) abort();
            sprintf(both, "%s. %s", r->error, where);
            result_fail(r, r->status, both);
            free(both);
        }
        ok = false;
    }
    return ok;
}

const Loader pg_loader = { 8 << 20, 100000, pg_load_begin, pg_load_send, pg_load_end, one, pg_script_rows };

const Engine pg_engine = { pg_open, pg_run, pg_close, pg_cancel, pg_cut, .loader = &pg_loader, .speaks = 'p', .title = "PostgreSQL", .tries = true };
