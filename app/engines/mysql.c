// MySQL's own protocol, written from its public description. One statement is sent at a time, and
// the server is never told that it may run several from one text.
#include "backup.h"
#include "begin.h"
#include "load.h"
#include "maria.h"
#include "pack.h"
#include "wire.h"
#include "papers.h"
#include "reading.h"
#include "since.h"
#include "vector.h"

#include <ctype.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rsa.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

enum {
    LONG_PASSWORD = 1, FOUND_ROWS = 2, LONG_FLAG = 4, WITH_DATABASE = 8, PROTOCOL_41 = 0x200, TLS = 0x800, TRANSACTIONS = 0x2000,
    SECURE_CONNECTION = 0x8000, MULTI_RESULTS = 0x20000, PLUGIN_AUTH = 0x80000, LONG_AUTH = 0x200000, NO_EOF = 0x1000000,
};
// What a client of MariaDB can say on top. The first bit of the usual ones stands for a client of MySQL and is left out then.
enum { TYPE_NAMES = 8 };
enum { IN_TRANSACTION = 1, MORE_RESULTS = 8, NO_BACKSLASHES = 0x200 };
enum { PIECE = 0xffffff, MOST_PACKET = 1 << 30 };

typedef struct {
    Wire wire;
    uint8_t next;
    uint32_t thread;
    uint16_t status, warnings;
    bool dead;
    // What the server calls its version, such as `9.4.0` or `5.5.5-10.11.6-MariaDB`, and the same as a number.
    char version[64];
    int number;
    bool maria, names_types, talked;
    // Tables whose columns were looked up, and their vectors, each as `schema\ntable\n` and `schema\ntable\ncolumn` with a zero behind.
    Buf tables, vectors;
    char *packet;
    size_t len, cap;
} Conn;

// A place in a packet. Reading past the end gives zeros and sets `bad`.
typedef struct { const uint8_t *p, *end; bool bad; } Cursor;

static uint64_t number(Cursor *c, int bytes) {
    if (c->end - c->p < bytes) { c->bad = true; c->p = c->end; return 0; }
    uint64_t v = 0;
    for (int i = 0; i < bytes; i++) v |= (uint64_t)c->p[i] << (8 * i);
    c->p += bytes;
    return v;
}

static const char *bytes(Cursor *c, uint64_t n) {
    if ((uint64_t)(c->end - c->p) < n) { c->bad = true; c->p = c->end; return ""; }
    const char *at = (const char *)c->p;
    c->p += n;
    return at;
}

static uint64_t counted(Cursor *c, bool *null) {
    uint64_t first = number(c, 1);
    if (null) *null = first == 0xfb;
    return first == 0xfc ? number(c, 2) : first == 0xfd ? number(c, 3) : first == 0xfe ? number(c, 8) : first == 0xfb ? 0 : first;
}

static char *string(Cursor *c) {
    uint64_t n = counted(c, NULL);
    const char *p = bytes(c, n);
    if (c->bad) n = 0;
    char *out = malloc(n + 1);
    if (!out) abort();
    memcpy(out, p, n);
    out[n] = 0;
    return out;
}

static const char *zero_ended(Cursor *c) {
    const uint8_t *stop = memchr(c->p, 0, (size_t)(c->end - c->p));
    if (!stop) { c->bad = true; return ""; }
    const char *at = (const char *)c->p;
    c->p = stop + 1;
    return at;
}

static bool receive(Conn *c) {
    c->len = 0;
    for (;;) {
        uint8_t head[4];
        if (!wire_exactly(&c->wire, head, 4)) break;
        size_t n = head[0] | (size_t)head[1] << 8 | (size_t)head[2] << 16;
        c->next = (uint8_t)(head[3] + 1);
        if (c->len + n > MOST_PACKET) break;
        if (c->len + n + 1 > c->cap) {
            c->cap = (c->len + n + 1) * 2;
            c->packet = realloc(c->packet, c->cap);
            if (!c->packet) abort();
        }
        if (!wire_exactly(&c->wire, c->packet + c->len, n)) break;
        c->len += n;
        c->packet[c->len] = 0;
        if (n < PIECE) return true;
    }
    c->dead = true;
    return false;
}

static bool transmit(Conn *c, const void *data, size_t len) {
    const char *p = data;
    for (;;) {
        size_t n = len < PIECE ? len : PIECE;
        uint8_t head[4] = { (uint8_t)n, (uint8_t)(n >> 8), (uint8_t)(n >> 16), c->next++ };
        if (!wire_send(&c->wire, head, 4) || !wire_send(&c->wire, p, n)) {
            c->dead = true;
            return false;
        }
        p += n;
        len -= n;
        if (n < PIECE) return true;
    }
}

static Cursor packet(const Conn *c) { return (Cursor){ (const uint8_t *)c->packet, (const uint8_t *)c->packet + c->len, false }; }
static uint8_t kind(const Conn *c) { return c->len ? (uint8_t)c->packet[0] : 0; }

static void lost(Conn *c, Result *r) {
    c->dead = true;
    result_fail(r, BQL_LOST, "The connection to the server was lost.");
}

// Where in the statement an error is, in characters from one, or zero.
static uint32_t find_error(const char *sql, unsigned code, const char *message) {
    if (!sql) return 0;
    const char *at = NULL;
    const char *quote = strstr(message, code == 1064 ? "near '" : "'");
    if (!quote) return 0;
    quote = strchr(quote, '\'') + 1;
    if (code == 1064) {
        const char *stop = NULL;
        for (const char *p = quote; (p = strstr(p, "' at line ")); p++) stop = p;
        if (!stop) return 0;
        long line = strtol(stop + 10, NULL, 10);
        const char *from = sql;
        while (--line > 0 && strchr(from, '\n')) from = strchr(from, '\n') + 1;
        size_t n = (size_t)(stop - quote);
        if (n == 0) at = sql + strlen(sql);
        for (const char *p = from; n && *p && !at; p++) if (strncmp(p, quote, n) == 0) at = p;
    } else if (code == 1054 || code == 1146 || code == 1305 || code == 1052) {
        const char *stop = strchr(quote, '\'');
        if (!stop) return 0;
        // The server writes the database before a table's name, even when the statement did not.
        for (const char *p = quote; p < stop; p++) if (*p == '.') quote = p + 1;
        size_t n = (size_t)(stop - quote);
        for (const char *p = sql; n && *p && !at; p++) {
            bool begins = p == sql || !(isalnum((unsigned char)p[-1]) || p[-1] == '_');
            if (begins && strncasecmp(p, quote, n) == 0 && !(isalnum((unsigned char)p[n]) || p[n] == '_')) at = p;
        }
    }
    if (!at) return 0;
    uint32_t place = 1;
    for (const char *p = sql; p < at; p++) place += ((unsigned char)*p & 0xc0) != 0x80;
    return place;
}

// Reads an error packet into `r`. Returns the server's error number.
static unsigned complain(Conn *c, Result *r, const char *sql) {
    Cursor p = packet(c);
    number(&p, 1);
    unsigned code = (unsigned)number(&p, 2);
    if (p.p < p.end && *p.p == '#') bytes(&p, 6);
    // 1053 and 4031 are the server saying goodbye.
    bool over = code == 1053 || code == 4031 || code == 1927;
    if (over) c->dead = true;
    if (!r) return code;
    char text[16];
    const char *message = (const char *)p.p;
    result_fail(r, over ? BQL_LOST : code == 1317 ? BQL_CANCELLED : BQL_ERROR, message);
    snprintf(text, sizeof text, "%u", code);
    free(r->code);
    r->code = copy_text(code == 1045 ? "28P01" : text);
    r->position = find_error(sql, code, message);
    return code;
}

static void digest(const char *name, uint8_t *out, const void *a, size_t an, const void *b, size_t bn) {
    EVP_MD_CTX *m = EVP_MD_CTX_new();
    EVP_DigestInit_ex(m, EVP_get_digestbyname(name), NULL);
    EVP_DigestUpdate(m, a, an);
    if (bn) EVP_DigestUpdate(m, b, bn);
    EVP_DigestFinal_ex(m, out, NULL);
    EVP_MD_CTX_free(m);
}

// The password's answer to the server's challenge. The password itself cannot be read from it.
static size_t answer(const char *plugin, const char *password, const uint8_t *salt, uint8_t out[32]) {
    size_t n = strlen(password);
    uint8_t one[32], two[32], three[32];
    if (!n) return 0;
    if (strcmp(plugin, "mysql_native_password") == 0) {
        digest("SHA1", one, password, n, NULL, 0);
        digest("SHA1", two, one, 20, NULL, 0);
        digest("SHA1", three, salt, 20, two, 20);
        for (int i = 0; i < 20; i++) out[i] = one[i] ^ three[i];
        return 20;
    }
    digest("SHA256", one, password, n, NULL, 0);
    digest("SHA256", two, one, 32, NULL, 0);
    digest("SHA256", three, two, 32, salt, 20);
    for (int i = 0; i < 32; i++) out[i] = one[i] ^ three[i];
    return 32;
}

static bool refuse(Result *r, const char *why) {
    result_fail(r, BQL_LOST, why);
    return false;
}

// The line ended before the server said a word about the user.
static bool hung_up(Conn *c, Result *r) {
    bool sent = false;
    if (!wire_papers_refused(&c->wire, &sent)) return refuse(r, "The server hung up while signing in.");
    refuse(r, sent ? "The server does not accept the client certificate of this connection." : "The server asks for a client certificate. Choose one on the Encryption page of this connection.");
    free(r->code);
    r->code = copy_text("certificate");
    return false;
}

// Whether nobody can stand between here and the server, because it is this computer or SSH leads there.
static bool nobody_between(const Session *s) {
    if ((s->ssh && *s->ssh) || (s->proxy_command && *s->proxy_command)) return true;
    char *host = wire_setting(s->target, "host", "localhost");
    bool here = !*host || *host == '/' || !strcasecmp(host, "localhost") || !strcmp(host, "::1") || !strncmp(host, "127.", 4);
    free(host);
    return here;
}

// Refuses to send a password over a line that others can read. The code is what the button to turn encryption on goes by.
static bool in_the_open(Result *r) {
    refuse(r, "This user's password would travel in a way that others on the network can read, so it was not sent. Turn encryption on for this connection.");
    free(r->code);
    r->code = copy_text("tls");
    return false;
}

// Sends the password locked with the server's public key, for a connection that is not encrypted. Anybody on the way could
// send a key of their own and read it, so that is only done where nobody can be.
static bool send_locked(Conn *c, Session *s, const char *password, const uint8_t *salt, uint8_t ask, Result *r) {
    if (!nobody_between(s)) return in_the_open(r);
    if (!transmit(c, &ask, 1) || !receive(c)) return hung_up(c, r);
    if (kind(c) != 1) return refuse(r, "The server did not send its key, so the password was not sent. Turn encryption on.");
    size_t n = strlen(password) + 1;
    uint8_t *mixed = malloc(n);
    if (!mixed) abort();
    for (size_t i = 0; i < n; i++) mixed[i] = (uint8_t)password[i] ^ salt[i % 20];
    BIO *text = BIO_new_mem_buf(c->packet + 1, (int)c->len - 1);
    EVP_PKEY *key = PEM_read_bio_PUBKEY(text, NULL, NULL, NULL);
    EVP_PKEY_CTX *e = key ? EVP_PKEY_CTX_new(key, NULL) : NULL;
    uint8_t out[1024];
    size_t size = sizeof out;
    bool ok = e && EVP_PKEY_encrypt_init(e) == 1 && EVP_PKEY_CTX_set_rsa_padding(e, RSA_PKCS1_OAEP_PADDING) == 1 &&
              EVP_PKEY_encrypt(e, out, &size, mixed, n) == 1;
    EVP_PKEY_CTX_free(e);
    EVP_PKEY_free(key);
    BIO_free(text);
    OPENSSL_cleanse(mixed, n);
    free(mixed);
    if (!ok) return refuse(r, "The server's key could not be used, so the password was not sent. Turn encryption on.");
    return transmit(c, out, size) || hung_up(c, r);
}

// PAM waits for the password without a word, and may ask one question after another behind it. Nobody is here to answer those.
static bool talk(Conn *c, const char *password, Result *r) {
    if (!transmit(c, password, strlen(password) + 1) || !receive(c)) return hung_up(c, r);
    if (kind(c) == 0) { c->talked = true; return true; }
    if (kind(c) == 0xff) {
        complain(c, r, NULL);
        r->status = BQL_LOST;
        return false;
    }
    char text[300];
    Cursor asked = packet(c);
    if (kind(c) == 1) number(&asked, 1);
    number(&asked, 1);
    snprintf(text, sizeof text, "After the password the server asks for more, which BloodQL cannot answer. It says %.*s", (int)(asked.end - asked.p > 150 ? 150 : asked.end - asked.p), (const char *)asked.p);
    return refuse(r, text);
}

static bool sign_in(Conn *c, Session *s, Result *r) {
    if (!receive(c)) return refuse(r, "The server did not answer the way MySQL does.");
    Cursor p = packet(c);
    uint8_t version = (uint8_t)number(&p, 1);
    if (version == 0xff) {
        complain(c, r, NULL);
        r->status = BQL_LOST;
        return false;
    }
    if (version != 10) return refuse(r, "This is not a MySQL server, or it is too old.");
    snprintf(c->version, sizeof c->version, "%s", zero_ended(&p));
    c->thread = (uint32_t)number(&p, 4);
    uint8_t salt[21] = { 0 };
    memcpy(salt, bytes(&p, 8), p.bad ? 0 : 8);
    number(&p, 1);
    uint32_t can = (uint32_t)number(&p, 2);
    number(&p, 3);
    can |= (uint32_t)number(&p, 2) << 16;
    number(&p, 1);
    bytes(&p, 6);
    uint32_t more = (uint32_t)number(&p, 4);
    // MySQL says with the first bit that it is one, and MariaDB with leaving it out. An old MariaDB sets it and says its name.
    c->maria = !(can & LONG_PASSWORD) || strstr(c->version, "MariaDB");
    c->names_types = !(can & LONG_PASSWORD) && more & TYPE_NAMES;
    c->number = mysql_number(c->version, c->maria);
    memcpy(salt + 8, bytes(&p, 13), p.bad ? 0 : 12);
    char plugin[64];
    snprintf(plugin, sizeof plugin, "%s", (can & PLUGIN_AUTH) && !p.bad ? zero_ended(&p) : "mysql_native_password");
    if (p.bad) return refuse(r, "The server did not answer the way MySQL does.");

    bool tls = wire_wants_tls(s->target);
    char *user = wire_setting(s->target, "user", ""), *database = wire_setting(s->target, "dbname", "");
    const char *password = s->password ? s->password : "";
    uint32_t flags = LONG_PASSWORD | FOUND_ROWS | LONG_FLAG | PROTOCOL_41 | TRANSACTIONS | SECURE_CONNECTION | MULTI_RESULTS | PLUGIN_AUTH | LONG_AUTH;
    flags |= (can & NO_EOF) | (tls ? TLS : 0) | (*database ? WITH_DATABASE : 0);
    size_t room = 200 + strlen(user) + strlen(database) + sizeof plugin;
    uint8_t *out = calloc(1, room);
    if (!out) abort();
    bool ok = false;
    for (int i = 0; i < 4; i++) out[i] = (uint8_t)(flags >> (8 * i));
    out[7] = 0x40;
    out[8] = 45;
    if (c->names_types) {
        out[0] &= (uint8_t)~LONG_PASSWORD;
        out[28] = TYPE_NAMES;
    }
    size_t n = 32;
    if (tls) {
        if (!(can & TLS)) {
            refuse(r, "This server does not offer encryption. Turn it off for this connection, or on at the server.");
            free(r->code);
            r->code = copy_text("tls");
            goto done;
        }
        if (!transmit(c, out, n)) { hung_up(c, r); goto done; }
        if (!wire_encrypt(&c->wire, s, r)) goto done;
    }
    if (strcmp(plugin, "mysql_native_password") != 0) strcpy(plugin, "caching_sha2_password");
    n += (size_t)sprintf((char *)out + n, "%s", user) + 1;
    size_t proof = answer(plugin, password, salt, out + n + 1);
    out[n] = (uint8_t)proof;
    n += 1 + proof;
    if (*database) n += (size_t)sprintf((char *)out + n, "%s", database) + 1;
    n += (size_t)sprintf((char *)out + n, "%s", plugin) + 1;
    if (!transmit(c, out, n)) { hung_up(c, r); goto done; }

    for (int step = 0; step < 8 && !ok; step++) {
        if (c->talked) { ok = true; break; }
        if (!receive(c)) { hung_up(c, r); break; }
        uint8_t what = kind(c);
        if (what == 0) {
            ok = true;
        } else if (what == 0xff) {
            unsigned code = complain(c, r, NULL);
            r->status = BQL_LOST;
            if (code == 1045 && !*password) { free(r->code); r->code = copy_text("password"); }
            break;
        } else if (what == 0xfe) {
            Cursor q = packet(c);
            number(&q, 1);
            snprintf(plugin, sizeof plugin, "%s", q.p < q.end ? zero_ended(&q) : "mysql_old_password");
            size_t given = (size_t)(q.end - q.p);
            if (given >= 20) memcpy(salt, q.p, 20);
            uint8_t reply[96];
            if (strcmp(plugin, "mysql_native_password") == 0 || strcmp(plugin, "caching_sha2_password") == 0) {
                transmit(c, reply, answer(plugin, password, salt, reply));
            } else if ((strcmp(plugin, "sha256_password") == 0 || strcmp(plugin, "mysql_clear_password") == 0) && c->wire.ssl) {
                transmit(c, password, strlen(password) + 1);
            } else if (strcmp(plugin, "sha256_password") == 0) {
                if (!send_locked(c, s, password, salt, 1, r)) break;
            } else if (strcmp(plugin, "client_ed25519") == 0 && given >= 32) {
                if (!maria_ed25519(password, q.p, reply)) { refuse(r, "The proof of the password could not be worked out."); break; }
                transmit(c, reply, *password ? 64 : 0);
            } else if (strcmp(plugin, "parsec") == 0 && given >= 32) {
                uint8_t challenge[32];
                memcpy(challenge, q.p, 32);
                // It tells how the password is kept only when it is asked, with nothing.
                if (!transmit(c, "", 0) || !receive(c)) { hung_up(c, r); break; }
                q = packet(c);
                if (kind(c) == 1) number(&q, 1);
                if (!maria_parsec(password, challenge, q.p, (size_t)(q.end - q.p), reply)) { refuse(r, "The server asked for the password in a way BloodQL does not know."); break; }
                transmit(c, reply, 96);
            } else if (strcmp(plugin, "dialog") == 0) {
                if (!(c->wire.ssl || nobody_between(s))) { in_the_open(r); break; }
                if (!talk(c, password, r)) break;
            } else {
                char text[200];
                if (strcmp(plugin, "mysql_clear_password") == 0) { in_the_open(r); break; }
                snprintf(text, sizeof text, "This user signs in with %s, which BloodQL does not know.", plugin);
                refuse(r, text);
                break;
            }
        } else if (what == 1 && c->len > 1 && c->packet[1] == 4) {
            if (c->wire.ssl) transmit(c, password, strlen(password) + 1);
            else if (!send_locked(c, s, password, salt, 2, r)) break;
        } else if (what != 1) {
            refuse(r, "The server did not answer the way MySQL does.");
            break;
        }
    }
done:
    OPENSSL_cleanse(out, room);
    free(out);
    free(user);
    free(database);
    return ok;
}

static void hang_up(Conn *c) {
    if (!c) return;
    wire_close(&c->wire);
    free(c->tables.data);
    free(c->vectors.data);
    free(c->packet);
    free(c);
}

static Conn *join(Session *s, const Tunnel *beside, bool second, Result *r) {
    Conn *c = calloc(1, sizeof *c);
    if (!c) abort();
    bool ok = second ? wire_open_beside(&c->wire, s, "3306", beside, r) : wire_open(&c->wire, s, "3306", r);
    if (ok) ok = sign_in(c, s, r);
    if (!ok) {
        hang_up(c);
        return NULL;
    }
    return c;
}

static bool command(Conn *c, const char *sql, size_t len) {
    char *out = malloc(len + 1);
    if (!out) abort();
    out[0] = 3;
    memcpy(out + 1, sql, len);
    c->next = 0;
    bool ok = transmit(c, out, len + 1);
    free(out);
    return ok;
}

// Skips what is left of an answer to a statement nobody needs rows from. Only for our own.
static bool simple(Conn *c, Result *r, const char *sql) {
    if (!command(c, sql, strlen(sql)) || !receive(c)) {
        if (r) lost(c, r);
        return false;
    }
    if (kind(c) == 0xff) {
        complain(c, r, NULL);
        return false;
    }
    Cursor p = packet(c);
    number(&p, 1);
    counted(&p, NULL);
    counted(&p, NULL);
    c->status = (uint16_t)number(&p, 2);
    return true;
}

// A proxy such as ProxySQL greets for the server behind it, as some MySQL. Only the server itself can say that it is MariaDB.
static bool ask_who(Conn *c) {
    if (c->maria) return true;
    if (!command(c, "SELECT VERSION()", 16) || !receive(c)) return false;
    if (kind(c) == 0xff || kind(c) == 0) return true;
    // The column, the end of the columns where the server still sends one, the row, and the end.
    if (!receive(c) || !receive(c)) return false;
    if (kind(c) == 0xfe && c->len < 9 && !receive(c)) return false;
    if (kind(c) == 0xff) return true;
    Cursor p = packet(c);
    bool null = false;
    uint64_t n = counted(&p, &null);
    const char *said = null ? NULL : bytes(&p, n);
    if (said && !p.bad && n < sizeof c->version && memmem(said, n, "MariaDB", 7)) {
        memcpy(c->version, said, n);
        c->version[n] = 0;
        c->maria = true;
        c->number = mysql_number(c->version, true);
    }
    return receive(c);
}

static bool mysql_open(Session *s, Result *r) {
    Conn *c = join(s, NULL, false, r);
    if (!c) return false;
    if (!simple(c, r, "SET NAMES utf8mb4")) {
        hang_up(c);
        return false;
    }
    if (!ask_who(c)) {
        lost(c, r);
        hang_up(c);
        return false;
    }
    wire_be_patient(&c->wire);
    pthread_mutex_lock(&s->lock);
    s->number = c->thread;
    s->conn = c;
    pthread_mutex_unlock(&s->lock);
    return true;
}

static void mysql_close(Session *s) {
    pthread_mutex_lock(&s->lock);
    Conn *c = s->conn;
    s->conn = NULL;
    pthread_mutex_unlock(&s->lock);
    if (c && !c->dead) {
        c->next = 0;
        transmit(c, "\1", 1);
    }
    hang_up(c);
}

static void option(Buf *b, const char *name, const char *value) {
    buf_say(b, name);
    buf_say(b, "=\"");
    for (const char *p = value; *p; p++) {
        if (*p == '"' || *p == '\\') buf_add(b, "\\", 1);
        if (*p == '\n') buf_add(b, "\\n", 2); else buf_add(b, p, 1);
    }
    buf_say(b, "\"\n");
}

void mysql_reach(Session *s, Reach *to) {
    Conn *c = s->conn;
    const char *v = mysql_said(c->version);
    sscanf(v, "%d.%d", &to->major, &to->minor);
    // Only the number, as `11.8.10-MariaDB-ubu2404` says more than anybody asked.
    snprintf(to->named, sizeof to->named, "%.*s", (int)strspn(v, "0123456789."), v);
    to->maria = c->maria;
    char *host = wire_setting(s->target, "host", "localhost"), *port = wire_setting(s->target, "port", "3306"), *user = wire_setting(s->target, "user", "");
    char *mode = wire_setting(s->target, "sslmode", "require"), *root = wire_setting(s->target, "sslrootcert", ""), *cert = wire_setting(s->target, "sslcert", ""), *key = wire_setting(s->target, "sslkey", "");
    char local[8];
    if (c->wire.tunnel) snprintf(local, sizeof local, "%d", tunnel_port(c->wire.tunnel));
    Buf *b = &to->options;
    buf_say(b, "[client]\nprotocol=TCP\n");
    option(b, "host", c->wire.tunnel ? "127.0.0.1" : host);
    option(b, "port", c->wire.tunnel ? local : port);
    option(b, "user", user);
    if (s->password && *s->password) option(b, "password", s->password);
    // Behind a tunnel the server has another name than its certificate.
    const char *how = !strcmp(mode, "disable") ? "DISABLED" : !strcmp(mode, "verify-ca") || (!strcmp(mode, "verify-full") && c->wire.tunnel) ? "VERIFY_CA" : !strcmp(mode, "verify-full") ? "VERIFY_IDENTITY" : "REQUIRED";
    if (c->maria) {
        // Its programs know other words. `loose` lets each kind pass over what it does not know.
        buf_say(b, !strcmp(how, "DISABLED") ? "loose-skip-ssl\n" : !strcmp(how, "REQUIRED") ? "loose-ssl\nloose-skip-ssl-verify-server-cert\n" : "loose-ssl\nloose-ssl-verify-server-cert\n");
    } else {
        option(b, "loose-ssl-mode", how);
        if (!strcmp(how, "DISABLED")) buf_say(b, "loose-get-server-public-key\n");
    }
    if (*root && strcmp(root, "system")) option(b, "ssl-ca", root);
    if (*cert) option(b, "ssl-cert", cert);
    char why[500];
    if (*key) option(b, "ssl-key", key);
    to->locked = *key && !key_opens(key, NULL, why, sizeof why);
    buf_add(b, "", 1);
    free(host); free(port); free(user); free(mode); free(root); free(cert); free(key);
}

// The protocol has no way to stop a statement, so a second connection asks for it.
static void mysql_cut(Session *s) {
    Conn *c = s->conn;
    wire_stop(&c->wire);
    tunnel_dead(c->wire.tunnel);
}

static void mysql_cancel(Session *s) {
    Conn *c = s->conn;
    Result *none = calloc(1, sizeof *none);
    if (!none) abort();
    Conn *second = join(s, c->wire.tunnel, true, none);
    if (second) {
        char sql[48];
        snprintf(sql, sizeof sql, "KILL QUERY %u", c->thread);
        simple(second, NULL, sql);
        hang_up(second);
    }
    free(none->error);
    free(none->code);
    free(none);
}

// Goes to the next word or sign of the statement, past comments. A comment that starts with an
// exclamation mark is run by the server, so its inside counts too.
static const char *skip(const char *p) { return over_space(p, 'm'); }

static const char *past_quote_as(const char *p, bool slashes, bool in_double) {
    char q = *p++;
    while (*p && *p != q) {
        if (*p == '\\' && p[1] && (q == '"' ? in_double : q == '\'' && slashes)) p++;
        p++;
    }
    return *p ? p + 1 : p;
}

static const char *past_quote(const char *p) { return past_quote_as(p, true, true); }

static bool word(const char *p, size_t n, const char *is) { return strlen(is) == n && strncasecmp(p, is, n) == 0; }

// Whether a query to measure stands behind ANALYZE.
static bool measures(const char *p) {
    p = skip(p);
    if (!strncasecmp(p, "format", 6)) {
        p = skip(p + 6);
        if (*p != '=') return false;
        p = skip(p + 1);
        if (strncasecmp(p, "json", 4)) return false;
        p = skip(p + 4);
    }
    while (*p == '(') p = skip(p + 1);
    size_t n = 0;
    while (isalnum((unsigned char)p[n]) || p[n] == '_' || p[n] == '$') n++;
    return word(p, n, "select") || word(p, n, "with") || word(p, n, "values");
}

// Whether this only plans a change. MariaDB refuses even that in a transaction that only reads.
static bool plans_change(const char *sql) {
    const char *p = skip(sql);
    if (strncasecmp(p, "explain", 7)) return false;
    p = skip(p + 7);
    if (!strncasecmp(p, "format", 6)) {
        p = skip(p + 6);
        if (*p != '=') return false;
        p = skip(p + 1);
        while (isalpha((unsigned char)*p)) p++;
        p = skip(p);
    }
    size_t n = 0;
    while (isalpha((unsigned char)p[n])) n++;
    return word(p, n, "update") || word(p, n, "delete") || word(p, n, "insert") || word(p, n, "replace");
}

// A read only transaction stops every change to tables. It does not stop a procedure that ends it,
// a server setting, or a file written on the server, so those never reach the server at all.
// What runs after connecting may also set something for its own session.
static const char *not_reading(const char *sql, bool starting, bool slashes, bool in_double) {
    static const char *const fine[] = { "select", "with", "show", "explain", "describe", "desc", "table", "values", "use", "help", "checksum" };
    static const char *const no = "Only reading is allowed here, and this statement does more than read.";
    // Sizes as they are now and not as they were a day ago. It is for this session alone.
    if (!strcmp(skip(sql), "set session information_schema_stats_expiry = 0")) return NULL;
    if (two_ways(sql)) return no;
    bool first = true, into = false, sets = false, initial = false;
    for (const char *p = skip(sql); *p; p = skip(p)) {
        if (sets && *p == '`') return no;
        if (*p == '\'' || *p == '"' || *p == '`') { p = past_quote_as(p, slashes, in_double); into = false; continue; }
        if (!isalpha((unsigned char)*p) && *p != '_') { if (*p != '(') into = false; p++; continue; }
        const char *from = p;
        while (isalnum((unsigned char)*p) || *p == '_' || *p == '$') p++;
        size_t n = (size_t)(p - from);
        if (first) {
            // Of MariaDB. With a query behind it that runs and tells how it went, and with a table it writes.
            bool ok = word(from, n, "analyze") && measures(p);
            for (size_t i = 0; i < sizeof fine / sizeof *fine; i++) ok |= word(from, n, fine[i]);
            sets = starting && word(from, n, "set");
            if (!ok && !sets) return no;
        } else if (sets) {
            // These change the server or an account and not only this session.
            static const char *const more[] = { "global", "persist", "persist_only", "password", "resource" };
            for (size_t i = 0; i < sizeof more / sizeof *more; i++) if (word(from, n, more[i])) return no;
            if (initial && word(from, n, "role")) return no;
            initial = word(from, n, "default");
        }
        if (into && (word(from, n, "outfile") || word(from, n, "dumpfile"))) return "Only reading is allowed here, and this would write a file on the server.";
        into = word(from, n, "into");
        first = false;
    }
    return NULL;
}

static void append(Buf *b, const char *data, size_t n) {
    if (b->len + n > b->cap) {
        b->cap = (b->len + n) * 2 + 64;
        b->data = realloc(b->data, b->cap);
        if (!b->data) abort();
    }
    memcpy(b->data + b->len, data, n);
    b->len += n;
}

// Puts the values where the question marks are, in hexadecimal. Nothing in such a value can end it
// early, whatever the server's settings say about quotes and backslashes.
static Buf fill_in(const Statement *st) {
    Buf out = { 0 };
    uint32_t used = 0;
    for (const char *p = st->sql; *p;) {
        if (*p == '\'' || *p == '"' || *p == '`') {
            const char *stop = past_quote(p);
            append(&out, p, (size_t)(stop - p));
            p = stop;
        } else if (*p == '#' || (*p == '-' && p[1] == '-' && (unsigned char)p[2] <= ' ')) {
            // A quote or a question mark in a comment means nothing.
            const char *stop = strchr(p, '\n');
            if (!stop) stop = p + strlen(p);
            append(&out, p, (size_t)(stop - p));
            p = stop;
        } else if (*p == '/' && p[1] == '*' && p[2] != '!' && p[2] != '+') {
            const char *stop = strstr(p + 2, "*/");
            stop = stop ? stop + 2 : p + strlen(p);
            append(&out, p, (size_t)(stop - p));
            p = stop;
        } else if (*p == '?' && (isdigit((unsigned char)p[1]) || used < st->params)) {
            // `?2` is the second value, wherever it stands, and a bare `?` the next one.
            uint32_t which = used;
            if (isdigit((unsigned char)p[1])) {
                char *stop;
                which = (uint32_t)strtoul(p + 1, &stop, 10) - 1;
                p = stop - 1;
            } else used++;
            const char *v = which < st->params ? st->values[which] : NULL;
            // `?2#` is a number that has to stand there as one, such as after `limit`.
            if (p[1] == '#' && p > st->sql && isdigit((unsigned char)*p)) {
                p += 2;
                size_t n = v ? strspn(v, "-0123456789.") : 0;
                if (n && !v[n] && !strchr(v + 1, '-')) append(&out, v, n); else append(&out, "NULL", 4);
                continue;
            }
            if (!v) append(&out, "NULL", 4);
            else if (!*v) append(&out, "_utf8mb4 ''", 11);
            else {
                append(&out, "_utf8mb4 0x", 11);
                for (size_t left = strlen(v); left;) {
                    char some[1024];
                    size_t n = left < sizeof some / 2 ? left : sizeof some / 2;
                    hex_of(some, v, n);
                    append(&out, some, n * 2);
                    v += n;
                    left -= n;
                }
            }
            p++;
        } else append(&out, p++, 1);
    }
    append(&out, "", 1);
    out.len--;
    return out;
}

static const char *type_name(uint8_t type, uint16_t flags, uint16_t charset, uint32_t length) {
    bool raw = charset == 63, positive = (flags & 32) != 0;
    if (flags & 256) return "enum";
    if (flags & 2048) return "set";
    switch (type) {
    case 0: case 246: return positive ? "decimal unsigned" : "decimal";
    case 1: return length == 1 ? "tinyint(1)" : positive ? "tinyint unsigned" : "tinyint";
    case 2: return positive ? "smallint unsigned" : "smallint";
    case 3: return positive ? "int unsigned" : "int";
    case 4: return "float";
    case 5: return "double";
    case 6: return "null";
    case 7: return "timestamp";
    case 8: return positive ? "bigint unsigned" : "bigint";
    case 9: return positive ? "mediumint unsigned" : "mediumint";
    case 10: case 14: return "date";
    case 11: return "time";
    case 12: return "datetime";
    case 13: return "year";
    case 15: case 253: return raw ? "varbinary" : "varchar";
    case 16: return "bit";
    case 242: return "vector";
    case 245: return "json";
    case 249: case 250: case 251: case 252: return raw ? "blob" : "text";
    case 254: return raw ? "binary" : "char";
    case 255: return "geometry";
    default: return "";
    }
}

static bool is_raw(const char *type) {
    return strcmp(type, "blob") == 0 || strcmp(type, "binary") == 0 || strcmp(type, "varbinary") == 0 || strcmp(type, "geometry") == 0;
}

// Bytes that are not text are shown in hexadecimal, and bits as the ones and zeros they are.
static void raw_value(Result *r, const char *data, size_t n, bool bits, uint32_t width, Buf *space) {
    space->len = 0;
    if (bits) {
        for (uint32_t i = width < n * 8 ? width : (uint32_t)(n * 8); i-- > 0;) append(space, (uint8_t)data[n - 1 - i / 8] >> (i % 8) & 1 ? "1" : "0", 1);
    } else {
        static const char hex[] = "0123456789abcdef";
        append(space, "0x", 2);
        for (size_t i = 0; i < n; i++) {
            char two[2] = { hex[(uint8_t)data[i] >> 4], hex[(uint8_t)data[i] & 15] };
            append(space, two, 2);
        }
    }
    r->raw = !bits;
    result_value(r, space->data, space->len, false);
}

static bool among(const Buf *all, const char *one, size_t n) {
    for (const char *p = all->data, *end = p + all->len; p && p < end; p += strlen(p) + 1) if (strlen(p) == n && !memcmp(p, one, n)) return true;
    return false;
}

static void hex_literal(Buf *b, const char *p, size_t n) {
    append(b, "_utf8mb4 x'", 11);
    for (size_t i = 0; i < n; i++) { char two[3]; hex_of(two, p + i, 1); append(b, two, 2); }
    append(b, "'", 1);
}

// MariaDB sends a vector as mere bytes and says nowhere that it is one. The rows are already on their way, so another connection
// asks which columns of the table are vectors, once for every table with bytes that could be one.
static void find_vectors(Session *s, Conn *c, Result *r) {
    if (!c->maria || c->number < MARIA + 110700) return;
    Conn *second = NULL;
    bool tried = false;
    for (uint32_t i = 0; i < r->columns; i++) {
        const char *place = r->places[i];
        if (!place || strcmp(r->types[i], "varbinary")) continue;
        const char *cut = strchr(place, '\n'), *column = cut ? strchr(cut + 1, '\n') : NULL;
        if (!column) continue;
        column++;
        if (!among(&c->tables, place, (size_t)(column - place))) {
            if (!tried) {
                Result none = { 0 };
                second = join(s, c->wire.tunnel, true, &none);
                free(none.error);
                free(none.code);
                tried = true;
            }
            if (!second) return;
            Buf sql = { 0 };
            static const char ask[] = "select column_name from information_schema.columns where data_type = 'vector' and table_schema = ";
            append(&sql, ask, sizeof ask - 1);
            hex_literal(&sql, place, (size_t)(cut - place));
            append(&sql, " and table_name = ", 18);
            hex_literal(&sql, cut + 1, (size_t)(column - cut - 2));
            bool ok = command(second, sql.data, sql.len) && receive(second) && kind(second) != 0xff;
            free(sql.data);
            // The column, for some servers a packet that ends the columns, and then the names.
            ok = ok && receive(second);
            for (bool first = true; ok && (ok = receive(second)); first = false) {
                if (kind(second) == 0xff) ok = false;
                if (!ok || kind(second) == 0xfe) { if (first && second->len == 5) continue; break; }
                Cursor p = packet(second);
                char *name = string(&p);
                append(&c->vectors, place, (size_t)(column - place));
                append(&c->vectors, name, strlen(name) + 1);
                free(name);
            }
            if (!ok) break;
            append(&c->tables, place, (size_t)(column - place));
            append(&c->tables, "", 1);
        }
        if (among(&c->vectors, place, strlen(place))) { free(r->types[i]); r->types[i] = copy_text("vector"); }
    }
    hang_up(second);
}

// Reads one set of rows, whose number of columns is in the packet at hand.
static bool rows(Session *s, Request *q, Result *r, const char *sql) {
    Conn *c = s->conn;
    Cursor p = packet(c);
    uint64_t said = counted(&p, NULL);
    // No table and no question has more, so this is not an answer of MySQL.
    if (said > 65535) { lost(c, r); return false; }
    uint32_t columns = (uint32_t)said;
    result_columns(r, columns);
    uint32_t *widths = calloc(columns ? columns : 1, sizeof *widths);
    if (!widths) abort();
    Buf space = { 0 };
    bool ok = false, stopped = false;
    for (uint32_t i = 0; i < columns; i++) {
        if (!receive(c)) goto gone;
        p = packet(c);
        char *part[6];
        for (int k = 0; k < 6; k++) part[k] = string(&p);
        r->names[i] = part[4];
        // The name of the column in its table is empty when it was worked out.
        if (part[3][0] && part[5][0]) {
            size_t n = strlen(part[1]) + strlen(part[3]) + strlen(part[5]) + 3;
            r->places[i] = malloc(n);
            if (!r->places[i]) abort();
            snprintf(r->places[i], n, "%s\n%s\n%s", part[1], part[3], part[5]);
        }
        for (int k = 0; k < 6; k++) if (k != 4) free(part[k]);
        const char *own = NULL;
        if (c->names_types) {
            uint64_t n = counted(&p, NULL);
            const char *extra = bytes(&p, n);
            if (!p.bad) own = maria_type((const uint8_t *)extra, n);
        }
        counted(&p, NULL);
        uint16_t charset = (uint16_t)number(&p, 2);
        widths[i] = (uint32_t)number(&p, 4);
        uint8_t type = (uint8_t)number(&p, 1);
        uint16_t flags = (uint16_t)number(&p, 2);
        r->type_ids[i] = type;
        r->types[i] = copy_text(own ? own : type_name(type, flags, charset, widths[i]));
        if (r->flow && (type == 0 || type == 246)) {
            // A file wants to know how large the numbers can be. The width counts the sign and the point.
            int scale = (int)number(&p, 1);
            char sized[40];
            snprintf(sized, sizeof sized, "decimal(%d,%d)", (int)widths[i] - (scale > 0) - !(flags & 32), scale);
            free(r->types[i]);
            r->types[i] = copy_text(sized);
        }
    }
    find_vectors(s, c, r);
    // Without the newer way of ending, a packet stands between the columns and the rows.
    bool old = false;
    for (bool first = true;; first = false) {
        if (!receive(c)) goto gone;
        uint8_t what = kind(c);
        if (what == 0xff) {
            unsigned code = complain(c, stopped ? NULL : r, sql);
            ok = stopped && code == 1317;
            if (stopped) c->status &= (uint16_t)~MORE_RESULTS;
            break;
        }
        if (what == 0xfe && c->len < PIECE && (c->len < 9 || !old)) {
            p = packet(c);
            number(&p, 1);
            if (c->len == 5) {
                c->warnings = (uint16_t)number(&p, 2);
                c->status = (uint16_t)number(&p, 2);
                if (first) { old = true; continue; }
            } else {
                counted(&p, NULL);
                counted(&p, NULL);
                c->status = (uint16_t)number(&p, 2);
                c->warnings = (uint16_t)number(&p, 2);
            }
            ok = true;
            break;
        }
        if (stopped) continue;
        if ((q->max_rows && r->rows >= q->max_rows) || r->truncated) {
            r->truncated = stopped = true;
            // Only reading may be cut short. Stopping a change would undo it.
            if (q->flags & BQL_READ_ONLY) mysql_cancel(s);
            continue;
        }
        p = packet(c);
        for (uint32_t i = 0; i < columns; i++) {
            bool null;
            uint64_t n = counted(&p, &null);
            const char *data = null ? "" : bytes(&p, n);
            if (p.bad) goto gone;
            bool bits = r->type_ids[i] == 16;
            if (!null && (bits || is_raw(r->types[i]))) raw_value(r, data, n, bits, widths[i], &space);
            else if (!null && !strcmp(r->types[i], "vector")) { vector_text(&space, data, n); result_value(r, space.data, space.len, false); }
            else result_value(r, data, n, null);
        }
    }
    r->affected = r->rows;
    free(widths);
    free(space.data);
    return ok;
gone:
    free(widths);
    free(space.data);
    for (uint32_t i = 0; i < columns; i++) {
        if (!r->names[i]) r->names[i] = copy_text("");
        if (!r->types[i]) r->types[i] = copy_text("");
    }
    lost(c, r);
    return false;
}

// Reads what the server had to say about the last statement. The connection is as it was after this.
static void tell_warnings(Session *s, uint32_t many) {
    Conn *c = s->conn;
    uint16_t status = c->status;
    static const char ask[] = "SHOW WARNINGS LIMIT 100";
    if (!command(c, ask, sizeof ask - 1) || !receive(c)) return;
    if (kind(c) == 0xff) { complain(c, NULL, ask); return; }
    Cursor p = packet(c);
    uint64_t columns = counted(&p, NULL);
    for (uint64_t i = 0; i < columns; i++) if (!receive(c)) return;
    uint32_t told = 0;
    for (bool first = true; receive(c); first = false) {
        if (kind(c) == 0xff) { complain(c, NULL, ask); break; }
        if (kind(c) == 0xfe && c->len < PIECE) { if (first && c->len == 5) continue; break; }
        p = packet(c);
        char *level = string(&p), *code = string(&p), *text = string(&p);
        session_note(s, !strcasecmp(level, "Note") ? 'i' : 'w', text);
        told++;
        free(level);
        free(code);
        free(text);
    }
    c->status = status;
    if (many > told && told) {
        char more[80];
        snprintf(more, sizeof more, "%u more like these.", many - told);
        session_note(s, 'i', more);
    }
}

static bool one_at(Session *s, Request *q, const Statement *st, Result *r, uint32_t index) {
    Conn *c = s->conn;
    const char *no = NULL;
    if (q->flags & BQL_READ_ONLY) {
        // The server says with every answer whether a backslash means something. Whether a double quote begins a name it does
        // not say, so the statement has to be harmless either way.
        bool slashes = !(c->status & NO_BACKSLASHES);
        for (int i = 0; i < 2 && !no; i++) {
            no = not_reading(st->sql, s->starting, slashes, i == 0 && slashes);
            if (!no) no = reaches_out(st->sql, 'm', slashes, i == 0 && slashes, s->agent);
        }
    }
    if (no) {
        result_fail(r, BQL_ERROR, no);
        free(r->code);
        r->code = copy_text("reading");
        return false;
    }
    Buf sql = st->params ? fill_in(st) : (Buf){ 0 };
    bool ok = st->params ? command(c, sql.data, sql.len) : command(c, st->sql, strlen(st->sql));
    free(sql.data);
    if (!ok) {
        lost(c, r);
        return false;
    }
    r->affected = 0;
    bool given = false;
    do {
        c->status = c->warnings = 0;
        if (!receive(c)) {
            lost(c, r);
            return false;
        }
        uint8_t what = kind(c);
        if (what == 0xff) {
            complain(c, r, st->sql);
            return false;
        }
        if (what == 0xfb) {
            // The server asks for a file from this computer. It gets nothing, whatever it asks for.
            transmit(c, "", 0);
            continue;
        }
        if (what == 0) {
            Cursor p = packet(c);
            number(&p, 1);
            r->affected = counted(&p, NULL);
            counted(&p, NULL);
            c->status = (uint16_t)number(&p, 2);
            c->warnings = (uint16_t)number(&p, 2);
        } else {
            // A procedure can give several sets of rows, and each is an answer of its own.
            if (given && q->flags & BQL_EACH) result_more(s, q, r, index);
            given = true;
            if (!rows(s, q, r, st->sql)) return false;
        }
    } while (c->status & MORE_RESULTS);
    const char *p = skip(st->sql);
    size_t n = 0;
    char said[32];
    for (; n < sizeof said - 1 && isalpha((unsigned char)p[n]); n++) said[n] = (char)toupper((unsigned char)p[n]);
    said[n] = 0;
    free(r->command);
    r->command = copy_text(said);
    if (c->warnings && s->listens && strcmp(said, "SHOW") != 0) tell_warnings(s, c->warnings);
    return true;
}

static bool one(Session *s, Request *q, const Statement *st, Result *r) { return one_at(s, q, st, r, 0); }

// A question of the app is asked in the words this server knows. What a person wrote is never looked at.
static bool in_its_words(Session *s, Request *q, const Statement *st, Result *r, uint32_t index) {
    Conn *c = s->conn;
    char *own = q->flags & BQL_OURS || (q->flags & BQL_LOOKS && !strncmp(st->sql, "{{", 2)) ? words_for(st->sql, c->number) : NULL;
    if (!own) return one_at(s, q, st, r, index);
    Statement said = *st;
    said.sql = own;
    bool ok = one_at(s, q, &said, r, index);
    free(own);
    return ok;
}

// Runs a statement in the transaction that is open, or opens one. When it fails only it is undone.
static bool by_hand(Session *s, Request *q, const Statement *st, Result *r, uint32_t index) {
    Conn *c = s->conn;
    bool ours = !controls(st->sql, 'm') && !s->open;
    if (ours && !simple(c, r, "START TRANSACTION")) return false;
    bool ok = one_at(s, q, st, r, index);
    if (c->dead) return ok;
    if (ours && !ok && !simple(c, NULL, "ROLLBACK") && !c->dead) simple(c, NULL, "ROLLBACK");
    // An error does not say whether the transaction is still open, and some errors end it. A stop that
    // arrives late can hit this instead, so it is asked twice.
    if (!ok && !c->dead && !simple(c, NULL, "DO 0") && !c->dead) simple(c, NULL, "DO 0");
    return ok;
}

static void attempt(Session *s, Request *q, Result *r) {
    Conn *c = s->conn;
    bool read = (q->flags & BQL_READ_ONLY) != 0, whole = (q->flags & BQL_ALL_OR_NOTHING) != 0;
    if (s->open && !(q->flags & BQL_HAND)) {
        result_fail(r, BQL_ERROR, "A transaction is open here. Commit it or roll it back first.");
        return;
    }
    // Our own changes are always checked strictly, so a value that does not fit is refused instead of cut.
    if (whole && !(simple(c, r, "SET @bql_mode = @@SESSION.sql_mode, SESSION sql_mode = 'STRICT_ALL_TABLES,NO_ENGINE_SUBSTITUTION'") && simple(c, r, "START TRANSACTION"))) return;
    if (!read) s->stage = 1;
    bool ok = true;
    uint32_t i = 0;
    for (; i < q->statements; i++) {
        const Statement *st = &q->list[i];
        // Where changes are allowed anyway, a plan for one may be asked for, and what it could have touched goes back.
        bool plan = c->maria && q->flags & BQL_TRIAL && plans_change(st->sql);
        if (read && !simple(c, r, plan ? "START TRANSACTION" : "START TRANSACTION READ ONLY")) { ok = false; break; }
        ok = q->flags & BQL_HAND ? by_hand(s, q, st, r, i) : in_its_words(s, q, st, r, i);
        s->open = !c->dead && !read && !whole && (c->status & IN_TRANSACTION) != 0;
        if (ok && st->expected >= 0 && r->affected != (uint64_t)st->expected) {
            char text[160];
            snprintf(text, sizeof text, "This would have changed %llu %s instead of %lld, so nothing was changed. The row may have been changed or deleted by someone else.",
                     (unsigned long long)r->affected, r->affected == 1 ? "row" : "rows", (long long)st->expected);
            result_fail(r, BQL_ERROR, text);
            free(r->code);
            r->code = copy_text("conflict");
            ok = false;
        }
        // Stopping can arrive just after the statement was done, and would then hit this one instead.
        if (read && !c->dead && !simple(c, NULL, "ROLLBACK") && !c->dead) simple(c, NULL, "ROLLBACK");
        if (!ok) break;
        result_step(s, q, r, i);
    }
    r->failed_at = ok ? 0 : i;
    if (whole && !c->dead) {
        if (ok) s->stage = 2;
        if (!simple(c, ok ? r : NULL, ok ? "COMMIT" : "ROLLBACK")) r->failed_at = i;
        if (!c->dead) simple(c, NULL, "SET SESSION sql_mode = @bql_mode");
    }
}

static void mysql_run(Session *s, Request *q, Result *r) {
    bool fresh = false;
    Conn *c = s->conn;
    if (c->dead || wire_gone(&c->wire)) {
        c->dead = true;
        mysql_close(s);
        if (s->open) { result_undone(s, r); return; }
        if (!session_open(s, r)) return;
        fresh = true;
    }
    bool was = s->open;
    attempt(s, q, r);
    c = s->conn;
    if (!c->dead) return;
    mysql_close(s);
    if (was || q->flags & BQL_HAND) { result_undone(s, r); return; }
    // Reading again is always safe, writing is not.
    if (fresh || s->cancelled || r->status != BQL_LOST || !(q->flags & BQL_READ_ONLY)) return;
    r->status = BQL_OK;
    if (session_open(s, r)) attempt(s, q, r);
}

// ---- rows from a file

// The statements that take the waiting rows over, which change what is there, add what is not, and empty the place.
typedef struct { char *change, *add, *empty; } MysqlPut;

static void mysql_forget(Load *l) {
    MysqlPut *own = l->own;
    if (!own) return;
    free(own->change);
    free(own->add);
    free(own->empty);
    free(own);
    l->own = NULL;
}

static MysqlPut *mysql_put_words(const Load *l) {
    MysqlPut *own = calloc(1, sizeof *own);
    if (!own) abort();
    Buf set = { 0 }, change = { 0 }, add = { 0 }, empty = { 0 };
    if (l->there == THERE_PUT && load_each(l, &set, OTHERS, ", ", "bloodql_b.@ = bloodql_a.@")) {
        // By itself, so a file may leave out columns that a new row would need.
        buf_say(&change, "UPDATE ");
        buf_say(&change, l->table);
        buf_say(&change, " bloodql_b JOIN ");
        load_waiting(l, &change);
        buf_say(&change, " bloodql_a ON ");
        load_each(l, &change, KEYS, " AND ", "bloodql_b.@ = bloodql_a.@");
        buf_say(&change, " SET ");
        buf_add(&change, set.data, set.len);
        buf_add(&change, "", 1);
    }
    load_names(l, &add, "INSERT INTO ");
    buf_say(&add, " SELECT ");
    load_each(l, &add, EVERY, ", ", "bloodql_a.@");
    buf_say(&add, " FROM ");
    load_waiting(l, &add);
    buf_say(&add, " bloodql_a WHERE NOT EXISTS (SELECT 1 FROM ");
    buf_say(&add, l->table);
    buf_say(&add, " bloodql_b WHERE ");
    load_each(l, &add, KEYS, " AND ", "bloodql_b.@ = bloodql_a.@");
    buf_add(&add, ")", 2);
    // TRUNCATE would end the transaction.
    buf_say(&empty, "DELETE FROM ");
    load_waiting(l, &empty);
    buf_add(&empty, "", 1);
    free(set.data);
    *own = (MysqlPut){ change.data, add.data, empty.data };
    return own;
}

// Takes one block over. Gives the number of the mistake, or zero.
static unsigned mysql_put(Conn *c, Load *l, Result *r) {
    MysqlPut *own = l->own;
    const char *const all[] = { own->change, own->add, own->empty };
    for (int i = 0; i < 3; i++) {
        if (!all[i]) continue;
        if (!command(c, all[i], strlen(all[i])) || !receive(c)) { lost(c, r); return 1; }
        if (kind(c) == 0xff) return complain(c, r, NULL);
        Cursor p = packet(c);
        number(&p, 1);
        uint64_t many = counted(&p, NULL);
        if (i == 1) l->fresh += many;
    }
    return 0;
}

static bool mysql_load_begin(Session *s, Load *l, Result *r) {
    Conn *c = s->conn;
    if (s->open) {
        result_fail(r, BQL_ERROR, "A transaction is open here. Commit it or roll it back first.");
        return false;
    }
    // A single command may not be longer than the server says.
    Statement ask = { .sql = "SELECT @@max_allowed_packet", .expected = -1 };
    Request q = { .flags = BQL_READ_ONLY };
    Result *said = result_new();
    uint64_t most = 0;
    if (one(s, &q, &ask, said) && result_number(said, &most)) l->largest = most;
    result_drop(said);
    if (l->there) {
        // The rows wait in a table of this session. It is made before the transaction and goes away at the end.
        Buf wait = { 0 }, make = { 0 };
        const char *to = l->table;
        load_make_waiting(l, &make);
        load_waiting(l, &wait);
        buf_add(&make, "", 1);
        buf_add(&wait, "", 1);
        bool ok = simple(c, r, make.data);
        l->table = wait.data;
        // Of rows with the same key the last one counts when it changes what is there, and otherwise the first one.
        load_names(l, &l->other, l->there == THERE_PUT ? "REPLACE INTO " : "INSERT INTO ");
        l->table = to;
        free(make.data);
        free(wait.data);
        if (!ok) return false;
        if (l->there != THERE_COUNT) l->own = mysql_put_words(l);
    } else load_names(l, &l->other, "INSERT INTO ");
    buf_say(&l->other, " VALUES ");
    if (l->largest > l->other.len + 1024) l->largest -= l->other.len + 1024;
    if (*l->before && !simple(c, r, l->before)) return false;
    l->made = *l->before;
    // Everything is checked strictly, and a backslash always means the same.
    if (simple(c, r, "SET @bql_mode = @@SESSION.sql_mode, SESSION sql_mode = 'STRICT_ALL_TABLES,NO_ENGINE_SUBSTITUTION'") && simple(c, r, "START TRANSACTION")) return true;
    if (l->made && *l->undo && !c->dead) simple(c, NULL, l->undo);
    mysql_forget(l);
    return false;
}

static bool mysql_load_send(Session *s, Load *l, Result *r) {
    Conn *c = s->conn;
    size_t head = l->other.len, from = l->starts[l->from], n = l->starts[l->from + l->many] - from;
    // The packet of a command begins with one byte that says what it is. The comma after the last row stays away.
    l->space.len = 0;
    buf_add(&l->space, "\3", 1);
    buf_add(&l->space, l->other.data, head);
    buf_add(&l->space, l->rows.data + from, n - 1);
    if (l->there == THERE_STAY) {
        buf_say(&l->space, " ON DUPLICATE KEY UPDATE ");
        load_each(l, &l->space, KEYS, ", ", "@ = VALUES(@)");
    }
    if (l->own && !simple(c, r, "SAVEPOINT bloodql_load")) { l->fatal = true; return false; }
    c->next = 0;
    l->fatal = true;
    if (!transmit(c, l->space.data, l->space.len) || !receive(c)) { lost(c, r); return false; }
    if (kind(c) != 0xff && !l->own) return true;
    // Behind the first statement the rows have another order, so their numbers say nothing.
    bool waiting = kind(c) != 0xff;
    unsigned code = waiting ? mysql_put(c, l, r) : complain(c, r, NULL);
    if (!code) return true;
    if (c->dead) return false;
    // What came before the mistake goes back as well.
    if (l->own && !simple(c, NULL, "ROLLBACK TO SAVEPOINT bloodql_load")) { lost(c, r); return false; }
    // What is wrong with one row, by its number in the documentation.
    static const unsigned rows[] = { 1022, 1048, 1062, 1169, 1216, 1264, 1265, 1292, 1364, 1366, 1367, 1406, 1411, 1416, 1425, 1452, 1525, 1526, 1586, 1644, 1690, 3140, 3141, 3156, 3157, 3617, 3819, 3903, 4025, 4078 };
    for (size_t i = 0; i < sizeof rows / sizeof *rows; i++) if (rows[i] == code) l->fatal = false;
    const char *at = NULL;
    for (const char *p = r->error; (p = strstr(p, " at row ")); p += 8) at = p;
    if (at && code != 1062) {
        if (!waiting) l->fault = strtoll(at + 8, NULL, 10) - 1;
        // The number of the row in our block means nothing to a person.
        r->error[at - r->error] = 0;
    }
    return false;
}

static bool mysql_load_end(Session *s, Load *l, Result *r, bool keep) {
    Conn *c = s->conn;
    mysql_forget(l);
    if (c->dead) {
        // The server takes the rows back by itself, and a new table has to go another way.
        if (!l->made || !*l->undo) return false;
        Result *said = result_new();
        mysql_close(s);
        if (mysql_open(s, said)) simple(s->conn, NULL, l->undo);
        result_drop(said);
        return false;
    }
    bool ok = simple(c, keep ? r : NULL, keep ? "COMMIT" : "ROLLBACK") || (!keep && !c->dead && simple(c, NULL, "ROLLBACK"));
    if (!c->dead) simple(c, NULL, "SET SESSION sql_mode = @bql_mode");
    if (l->there && !c->dead) {
        Buf drop = { 0 };
        buf_say(&drop, "DROP TEMPORARY TABLE IF EXISTS ");
        load_waiting(l, &drop);
        buf_add(&drop, "", 1);
        simple(c, NULL, drop.data);
        free(drop.data);
    }
    if (!(ok && keep) && l->made && *l->undo && !c->dead) simple(c, NULL, l->undo);
    return ok && keep;
}

const Loader mysql_loader = { 4 << 20, 100000, mysql_load_begin, mysql_load_send, mysql_load_end, one, NULL };

const Engine mysql_engine = { mysql_open, mysql_run, mysql_close, mysql_cancel, mysql_cut, .loader = &mysql_loader, .speaks = 'm', .title = "MySQL" };
