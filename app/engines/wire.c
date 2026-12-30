#include "wire.h"
#include "begin.h"
#include "papers.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <libpq-fe.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/x509v3.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

enum { ROOM = 32768, PATIENCE = 10 };

// libpq does not know servercert. Remove that one keyword while preserving the rest of its grammar.
static char *without_pin(const char *target, char **pin) {
    char *text = copy_text(target), *out = text;
    for (const char *p = target; *p;) {
        const char *start = p;
        while (isspace((unsigned char)*p)) p++;
        if (!*p) break;
        const char *key = p;
        while (*p && *p != '=' && !isspace((unsigned char)*p)) p++;
        bool ours = p - key == 10 && !memcmp(key, "servercert", 10);
        while (isspace((unsigned char)*p)) p++;
        if (*p++ != '=') goto bad;
        while (isspace((unsigned char)*p)) p++;
        bool quoted = *p == '\'';
        if (quoted) p++;
        const char *value = p;
        while (*p && (quoted ? *p != '\'' : !isspace((unsigned char)*p))) {
            if (*p == '\\') {
                if (!p[1]) goto bad;
                p++;
            }
            p++;
        }
        const char *end = p;
        if (quoted && *p++ != '\'') goto bad;
        if (!ours) {
            memcpy(out, start, (size_t)(p - start));
            out += p - start;
        } else {
            if (value == end) goto bad;
            free(*pin);
            *pin = copy_bytes((const uint8_t *)value, (size_t)(end - value));
            char *decoded = *pin;
            for (; value < end; value++) {
                if (*value == '\\') value++;
                *decoded++ = *value;
            }
            *decoded = 0;
        }
    }
    *out = 0;
    return text;
bad:
    free(text);
    free(*pin);
    *pin = NULL;
    return NULL;
}

bool wire_server_pin(const char *target, char **pin) {
    *pin = NULL;
    PQconninfoOption *all = PQconninfoParse(target, NULL);
    if (!all) {
        char *text = without_pin(target, pin);
        if (text && *pin) all = PQconninfoParse(text, NULL);
        free(text);
    }
    if (!all) { free(*pin); *pin = NULL; return false; }
    PQconninfoFree(all);
    return true;
}

// Every engine's connection text is written the way the Postgres library reads them.
char *wire_setting(const char *target, const char *name, const char *otherwise) {
    PQconninfoOption *all = PQconninfoParse(target, NULL);
    if (!all && strstr(target, "servercert")) {
        char *pin = NULL, *text = without_pin(target, &pin);
        if (text && pin) all = PQconninfoParse(text, NULL);
        free(text);
        free(pin);
    }
    char *out = NULL;
    for (PQconninfoOption *o = all; o && o->keyword; o++) {
        if (strcmp(o->keyword, name) == 0 && o->val && *o->val) out = copy_text(o->val);
    }
    PQconninfoFree(all);
    return out ? out : copy_text(otherwise);
}

char *wire_host(const Session *s) {
    char *host = s->moved_host ? copy_text(s->moved_host) : wire_setting(s->target, "host", "localhost");
    host[strcspn(host, "\\")] = 0;
    return host;
}
char *wire_port(const Session *s, const char *otherwise) { return s->moved_port ? copy_text(s->moved_port) : wire_setting(s->target, "port", otherwise); }

bool wire_wants_tls(const char *target) {
    char *mode = wire_setting(target, "sslmode", "require");
    bool wants = strcmp(mode, "disable") != 0;
    free(mode);
    return wants;
}

static void timeouts(int fd, int seconds) {
    struct timeval t = { .tv_sec = seconds };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof t);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &t, sizeof t);
}

// Notices within a minute that the other side is gone, even when it never said so.
static void keep_alive(int fd) {
    int on = 1, idle = 30, every = 10, tries = 3;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
    setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &on, sizeof on);
#ifdef __APPLE__
    setsockopt(fd, IPPROTO_TCP, TCP_KEEPALIVE, &idle, sizeof idle);
#else
    setsockopt(fd, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof idle);
    int most = 30000;
    setsockopt(fd, IPPROTO_TCP, TCP_USER_TIMEOUT, &most, sizeof most);
#endif
    setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &every, sizeof every);
    setsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &tries, sizeof tries);
}

// Returns the socket, or -1 with `errno` set.
static int reach(const struct sockaddr *to, socklen_t len, int patience) {
    int fd = socket(to->sa_family, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    int flags = fcntl(fd, F_GETFL);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    int why = 0;
    if (connect(fd, to, len) != 0) {
        why = errno;
        if (why == EINPROGRESS) {
            struct pollfd p = { .fd = fd, .events = POLLOUT };
            int ready;
            do ready = poll(&p, 1, patience * 1000); while (ready < 0 && errno == EINTR);
            socklen_t n = sizeof why;
            if (ready == 0) why = ETIMEDOUT;
            else if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &why, &n) != 0) why = errno;
        }
    }
    if (why) {
        close(fd);
        errno = why;
        return -1;
    }
    fcntl(fd, F_SETFL, flags);
    timeouts(fd, patience);
    return fd;
}

static bool dial(Wire *w, const char *host, const char *port, int patience, Result *r) {
    char text[700];
    w->fd = -1;
    if (host[0] == '/') {
        struct sockaddr_un a = { .sun_family = AF_UNIX };
        if (strlen(host) < sizeof a.sun_path) {
            strcpy(a.sun_path, host);
            w->fd = reach((struct sockaddr *)&a, sizeof a, patience);
        } else errno = ENAMETOOLONG;
        if (w->fd < 0) {
            snprintf(text, sizeof text, "Could not connect to %s. %s.", host, strerror(errno));
            result_fail(r, BQL_LOST, text);
        }
        return w->fd >= 0;
    }
    struct addrinfo want = { .ai_socktype = SOCK_STREAM }, *all = NULL;
    int bad = getaddrinfo(host, port, &want, &all);
    if (bad) {
        snprintf(text, sizeof text, "Could not find the server %s. %s.", host, gai_strerror(bad));
        result_fail(r, BQL_LOST, text);
        return false;
    }
    int why = 0;
    for (struct addrinfo *a = all; a && w->fd < 0; a = a->ai_next) {
        w->fd = reach(a->ai_addr, a->ai_addrlen, patience);
        if (w->fd < 0) why = errno;
    }
    freeaddrinfo(all);
    if (w->fd < 0) {
        snprintf(text, sizeof text, "Could not connect to %s on port %s. %s.", host, port, strerror(why));
        result_fail(r, BQL_LOST, text);
        return false;
    }
    keep_alive(w->fd);
    return true;
}

bool wire_open_beside(Wire *w, Session *s, const char *port, const Tunnel *tunnel, Result *r) {
    memset(w, 0, sizeof *w);
    char local[8];
    char *host = wire_host(s), *asked = wire_port(s, port);
    if (tunnel) snprintf(local, sizeof local, "%d", tunnel_port(tunnel));
    char *seconds = wire_setting(s->target, "connect_timeout", "");
    long wait = strtol(seconds, NULL, 10);
    free(seconds);
    int patience = wait > 0 && wait < PATIENCE ? (int)wait : PATIENCE;
    bool ok = tunnel ? dial(w, "127.0.0.1", local, patience, r) : dial(w, host, asked, patience, r);
    free(host);
    free(asked);
    if (!ok) return false;
    w->data = malloc(ROOM);
    if (!w->data) abort();
    return true;
}

bool wire_open(Wire *w, Session *s, const char *port, Result *r) {
    Tunnel *tunnel = NULL;
    if (tunnel_wanted(s)) {
        char *host = wire_host(s), *asked = wire_port(s, port);
        tunnel = tunnel_open(s, host, asked, r);
        free(host);
        free(asked);
        if (!tunnel) return false;
    }
    if (!wire_open_beside(w, s, port, tunnel, r)) {
        tunnel_close(tunnel);
        return false;
    }
    w->tunnel = tunnel;
    return true;
}

static bool tls_failed(Wire *w, const char *what, const char *host, Result *r) {
    char text[600];
    long check = w->ssl ? SSL_get_verify_result(w->ssl) : X509_V_OK;
    unsigned long e = ERR_peek_last_error();
    const char *why = e ? ERR_reason_error_string(e) : NULL;
    if (check != X509_V_OK) papers_say(check, host, text, sizeof text);
    else if (why && (strstr(why, "wrong version number") || strstr(why, "packet length too long"))) snprintf(text, sizeof text, "This port does not take encrypted connections. Use the port that does, or turn encryption off for this connection.");
    else snprintf(text, sizeof text, "%s %s.", what, why ? why : "The server hung up");
    result_fail(r, BQL_LOST, text);
    free(r->code);
    r->code = copy_text(check != X509_V_OK ? "certificate" : "tls");
    ERR_clear_error();
    return false;
}

static X509 *read_pin(const char *path) {
    FILE *file = fopen(path, "rb");
    if (!file) return NULL;
    X509 *cert = PEM_read_X509(file, NULL, NULL, NULL);
    if (!cert) {
        ERR_clear_error();
        rewind(file);
        cert = d2i_X509_fp(file, NULL);
    }
    fclose(file);
    return cert;
}

static bool pins_equal(SSL *ssl, X509 *pin) {
    X509 *peer = SSL_get1_peer_certificate(ssl);
    unsigned char *actual = NULL, *expected = NULL;
    int n = peer ? i2d_X509(peer, &actual) : 0, m = i2d_X509(pin, &expected);
    bool equal = n > 0 && n == m && memcmp(actual, expected, (size_t)n) == 0;
    OPENSSL_free(actual);
    OPENSSL_free(expected);
    X509_free(peer);
    return equal;
}

static bool pin_failed(Result *r, const char *why) {
    result_fail(r, BQL_LOST, why);
    free(r->code);
    r->code = copy_text("certificate");
    ERR_clear_error();
    return false;
}

static bool seal_line(Wire *w, Session *s, Result *r, BIO *transport, const char *path, bool strict) {
    if (!path && !papers_there(s, r)) { BIO_free_all(transport); return false; }
    X509 *pin = path ? read_pin(path) : NULL;
    if (path && !pin) {
        BIO_free_all(transport);
        return pin_failed(r, "The file chosen for the SQL Server certificate does not contain a readable PEM or DER certificate.");
    }
    char *mode = wire_setting(s->target, "sslmode", transport || strict ? "verify-full" : "require"), *ca = wire_setting(s->target, "sslrootcert", "");
    char *certificate = wire_setting(s->target, "sslcert", ""), *key = wire_setting(s->target, "sslkey", "");
    // The name a person gave is for the server at the address they gave, and not for one it sends on to.
    char *host = s->server_name && !s->moved_host ? copy_text(s->server_name) : wire_host(s);
    bool full = !pin && strcmp(mode, "verify-full") == 0;
    bool check = !pin && (full || strcmp(mode, "verify-ca") == 0), ok = true;
    char *unlocked = NULL;
    ERR_clear_error();
    w->ctx = SSL_CTX_new(TLS_client_method());
    if (!w->ctx) { ok = tls_failed(w, "Could not start an encrypted connection.", host, r); goto done; }
    SSL_CTX_set_min_proto_version(w->ctx, TLS1_2_VERSION);
    // TDS 7.x uses the TLS 1.2 handshake inside PRELOGIN packets.
    if (transport) {
        SSL_CTX_set_max_proto_version(w->ctx, TLS1_2_VERSION);
        SSL_CTX_set_options(w->ctx, SSL_OP_NO_RENEGOTIATION);
    }
    static const unsigned char tds8[] = "\x07tds/8.0";
    if (strict && SSL_CTX_set_alpn_protos(w->ctx, tds8, sizeof tds8 - 1) != 0) abort();
    if (check) {
        SSL_CTX_set_verify(w->ctx, SSL_VERIFY_PEER, NULL);
        bool own = *ca && strcmp(ca, "system") != 0;
        if ((own ? SSL_CTX_load_verify_locations(w->ctx, ca, NULL) : SSL_CTX_set_default_verify_paths(w->ctx)) != 1) ok = tls_failed(w, "The CA file could not be read.", host, r);
    }
    if (ok && *certificate) {
        char why[500], *opens = secret_of(s, s->key_password, "#key");
        ok = key_opens(key, opens, why, sizeof why);
        if (!ok) { result_fail(r, BQL_LOST, why); free(r->code); r->code = copy_text("key"); }
        unlocked = opens;
        SSL_CTX_set_default_passwd_cb_userdata(w->ctx, opens);
    }
    if (ok && *certificate && (SSL_CTX_use_certificate_chain_file(w->ctx, certificate) != 1 || SSL_CTX_use_PrivateKey_file(w->ctx, key, SSL_FILETYPE_PEM) != 1)) {
        ok = tls_failed(w, "The client certificate or its key could not be used.", host, r);
    }
    SSL_CTX_set_default_passwd_cb_userdata(w->ctx, NULL);
    secret_wipe(unlocked);
    if (ok) {
        w->ssl = SSL_new(w->ctx);
        if (!w->ssl) abort();
        unsigned char ip[16];
        bool address = inet_pton(AF_INET, host, ip) == 1 || inet_pton(AF_INET6, host, ip) == 1;
        if (!address) SSL_set_tlsext_host_name(w->ssl, host);
        if (full) {
            if (address) X509_VERIFY_PARAM_set1_ip_asc(SSL_get0_param(w->ssl), host);
            else SSL_set1_host(w->ssl, host);
        }
        if (transport) {
            SSL_set_bio(w->ssl, transport, transport);
            transport = NULL;
        } else SSL_set_fd(w->ssl, w->fd);
        SSL_set_mode(w->ssl, SSL_MODE_AUTO_RETRY);
        if (SSL_connect(w->ssl) != 1) ok = tls_failed(w, "Could not start an encrypted connection.", host, r);
        else if (pin && !pins_equal(w->ssl, pin)) ok = pin_failed(r, "SQL Server presented a different certificate than the one chosen for this connection.");
        else papers_keep(s, w->ssl);
    }
done:
    BIO_free_all(transport);
    X509_free(pin);
    free(mode);
    free(ca);
    free(certificate);
    free(key);
    free(host);
    return ok;
}

bool wire_encrypt(Wire *w, Session *s, Result *r) { return seal_line(w, s, r, NULL, NULL, false); }

bool wire_encrypt_tds(Wire *w, Session *s, Result *r, BIO *transport, const char *pin) {
    return seal_line(w, s, r, transport, pin, false);
}

bool wire_encrypt_strict(Wire *w, Session *s, Result *r, const char *pin) { return seal_line(w, s, r, NULL, pin, true); }

void wire_be_patient(Wire *w) { timeouts(w->fd, 0); }
void wire_patience(Wire *w, int seconds) { timeouts(w->fd, seconds); }
void wire_stop(Wire *w) { if (w->fd >= 0) shutdown(w->fd, SHUT_RDWR); }

static void drop_tls(Wire *w) {
    if (w->ssl) {
        SSL_set_quiet_shutdown(w->ssl, 1);
        SSL_free(w->ssl);
    }
    SSL_CTX_free(w->ctx);
    w->ssl = NULL;
    w->ctx = NULL;
}

void wire_close(Wire *w) {
    drop_tls(w);
    if (w->fd >= 0 && w->data) close(w->fd);
    tunnel_close(w->tunnel);
    free(w->data);
    memset(w, 0, sizeof *w);
    w->fd = -1;
}

bool wire_gone(Wire *w) {
    if (w->from < w->to) return false;
    struct pollfd p = { .fd = w->fd, .events = POLLIN };
    // A server says nothing on its own, so anything to read here is its goodbye.
    return poll(&p, 1, 0) != 0;
}

bool wire_send(Wire *w, const void *data, size_t len) {
    const char *p = data;
    while (len) {
        ssize_t n;
        if (w->ssl) {
            size_t wrote = 0;
            ERR_clear_error();
            n = SSL_write_ex(w->ssl, p, len, &wrote) == 1 ? (ssize_t)wrote : -1;
        } else {
            do n = send(w->fd, p, len, 0); while (n < 0 && errno == EINTR);
        }
        if (n <= 0) return false;
        p += n;
        len -= (size_t)n;
    }
    return true;
}

static size_t fetch(Wire *w, void *out, size_t room) {
    if (w->ssl) {
        size_t n = 0;
        ERR_clear_error();
        return SSL_read_ex(w->ssl, out, room, &n) == 1 ? n : 0;
    }
    ssize_t n;
    do n = recv(w->fd, out, room, 0); while (n < 0 && errno == EINTR);
    return n > 0 ? (size_t)n : 0;
}

size_t wire_some(Wire *w, void *out, size_t room) {
    if (w->from == w->to) {
        if (room >= ROOM) return fetch(w, out, room);
        w->from = 0;
        w->to = fetch(w, w->data, ROOM);
    }
    size_t n = w->to - w->from;
    if (n > room) n = room;
    memcpy(out, w->data + w->from, n);
    w->from += n;
    return n;
}

bool wire_papers_refused(const Wire *w, bool *sent) {
    if (!w->ssl) return false;
    *sent = SSL_get_certificate(w->ssl) != NULL;
    // With TLS 1.3 this only arrives after the line seemed open.
    switch (ERR_GET_REASON(ERR_peek_last_error())) {
        case SSL_R_TLSV1_ALERT_UNKNOWN_CA: case SSL_R_SSLV3_ALERT_BAD_CERTIFICATE: case SSL_R_SSLV3_ALERT_UNSUPPORTED_CERTIFICATE:
        case SSL_R_SSLV3_ALERT_CERTIFICATE_REVOKED: case SSL_R_SSLV3_ALERT_CERTIFICATE_EXPIRED: case SSL_R_SSLV3_ALERT_CERTIFICATE_UNKNOWN:
        case SSL_R_TLSV13_ALERT_CERTIFICATE_REQUIRED: return true;
        default: return false;
    }
}

bool wire_exactly(Wire *w, void *out, size_t len) {
    char *p = out;
    while (len) {
        size_t n = wire_some(w, p, len);
        if (!n) return false;
        p += n;
        len -= n;
    }
    return true;
}
