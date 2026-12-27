#include "begin.h"
#include "load.h"
#include "reading.h"
#include "signin.h"
#include "tds.h"
#include "wire.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <netdb.h>
#include <openssl/err.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

enum { IO_TIMEOUT = 10000, STOP_TIMEOUT = 1000, ROW_LIMIT = 128 << 20 };

typedef struct {
    Wire wire;
    int wake[2];
    uint64_t transaction;
    size_t packet_size;
    uint8_t collation[5];
    uint16_t spid;
    // `attended` is a stop that was asked for, and `enough` one because all the rows that anybody wants are here.
    // Rows of an import may wait for as long as somebody else has the table, and `patient` says that these are such.
    // The server hears of a stop only behind the rows, which it may not read for long. So what was stopped gets a moment
    // to end well, in which the connection can be kept.
    bool patient, stopping, loading;
    TdsStream *rows;
    bool dead, ready, interruptible, attended, enough, counted, measuring, several, quiet, waited, strict, silent;
    // Where the server wants this session to go instead, which it says while somebody signs in.
    char *next_host;
    unsigned next_port;
    // What it asks somebody with a Windows account, and whether it takes an access token.
    Buf asks;
    bool takes_token, asks_more;
    int64_t attention_until, login_until;
    // What came out of the encryption and nobody took yet, so that a number of four bytes does not go through it alone.
    size_t at, had;
    uint8_t inbox[16384];
} SqlServer;

typedef struct {
    TdsPackets in;
    bool framed;
} TlsTransport;

static bool bio_take(void *arg, void *to, size_t len) {
    BIO *socket = arg;
    char *p = to;
    while (len) {
        int got = BIO_read(socket, p, (int)len);
        if (got <= 0) return false;
        p += got;
        len -= (size_t)got;
    }
    return true;
}

static bool bio_send(void *arg, const void *data, size_t len) {
    BIO *socket = arg;
    const char *p = data;
    while (len) {
        int sent = BIO_write(socket, p, (int)len);
        if (sent <= 0) return false;
        p += sent;
        len -= (size_t)sent;
    }
    return true;
}

static int tls_read(BIO *bio, char *out, int len) {
    BIO_clear_retry_flags(bio);
    if (len <= 0) return 0;
    TlsTransport *t = BIO_get_data(bio);
    BIO *socket = BIO_next(bio);
    if (t->framed) {
        while (!t->in.left) if (!tds_packet(&t->in)) return -1;
    }
    if (t->in.left && (size_t)len > t->in.left) len = (int)t->in.left;
    int got = BIO_read(socket, out, len);
    if (got > 0 && t->in.left) t->in.left -= (size_t)got;
    BIO_copy_next_retry(bio);
    return got;
}

static int tls_write(BIO *bio, const char *data, int len) {
    BIO_clear_retry_flags(bio);
    if (len <= 0) return 0;
    TlsTransport *t = BIO_get_data(bio);
    BIO *socket = BIO_next(bio);
    if (t->framed) return tds_send(bio_send, socket, TDS_INITIAL_PACKET, TDS_PRELOGIN, data, (size_t)len) ? len : -1;
    int sent = BIO_write(socket, data, len);
    BIO_copy_next_retry(bio);
    return sent;
}

static long tls_ctrl(BIO *bio, int command, long number, void *arg) {
    return BIO_ctrl(BIO_next(bio), command, number, arg);
}

static int tls_destroy(BIO *bio) { free(BIO_get_data(bio)); return 1; }

static BIO_METHOD *tls_method;
static pthread_once_t tls_once = PTHREAD_ONCE_INIT;

static void make_tls_method(void) {
    tls_method = BIO_meth_new(BIO_get_new_index() | BIO_TYPE_FILTER, "TDS PRELOGIN");
    if (!tls_method || !BIO_meth_set_read(tls_method, tls_read) || !BIO_meth_set_write(tls_method, tls_write) ||
        !BIO_meth_set_ctrl(tls_method, tls_ctrl) || !BIO_meth_set_destroy(tls_method, tls_destroy)) abort();
}

static BIO *tls_transport(int fd, TlsTransport **state) {
    pthread_once(&tls_once, make_tls_method);
    BIO *bio = BIO_new(tls_method), *socket = BIO_new_socket(fd, BIO_NOCLOSE);
    TlsTransport *t = calloc(1, sizeof *t);
    if (!bio || !socket || !t) abort();
    t->in = (TdsPackets){ .take = bio_take, .arg = socket, .type = TDS_REPLY, .alternative = TDS_PRELOGIN };
    t->framed = true;
    BIO_set_init(bio, 1);
    BIO_set_data(bio, t);
    *state = t;
    return BIO_push(bio, socket);
}

static bool failure(Result *r, uint32_t status, const char *code, const char *message) {
    result_fail(r, status, message);
    free(r->code);
    r->code = code ? copy_text(code) : NULL;
    return false;
}

static bool bad_reply(SqlServer *c, Result *r) {
    c->dead = true;
    if (r->status != BQL_OK) return false;
    // Whatever was asked for came before that.
    if (c->enough) return true;
    if (c->attended) return failure(r, BQL_CANCELLED, NULL, "The query was stopped and the SQL Server connection was closed.");
    return failure(r, BQL_LOST, "tds", "The SQL Server connection ended or sent a response BloodQL could not read.");
}

static bool wire_take(void *arg, void *to, size_t len) { return wire_exactly(arg, to, len); }
static bool wire_write(void *arg, const void *data, size_t len) { return wire_send(arg, data, len); }

static bool prelogin(SqlServer *c, Session *s, Result *r, const char *pin, bool token) {
    Buf message = { 0 };
    tds_prelogin(&message, true, token);
    bool sent = tds_send(wire_write, &c->wire, c->packet_size, TDS_PRELOGIN, message.data, message.len);
    message.len = 0;
    TdsPackets p = { .take = wire_take, .arg = &c->wire, .type = TDS_REPLY };
    while (sent && tds_available(&p)) {
        if (p.left > 65535 - message.len) { sent = false; break; }
        tds_reserve(&message, message.len + p.left);
        size_t len = p.left;
        if (!tds_payload(&p, message.data + message.len, len)) break;
        message.len += len;
    }
    int encryption = sent && !p.bad ? tds_encryption(message.data, message.len) : -1;
    c->silent = !message.len;
    c->takes_token = tds_takes_token(message.data, message.len);
    free(message.data);
    if (encryption < 0) return bad_reply(c, r);
    // It is encrypted already, and what the server says about it here has no meaning.
    if (c->strict) return true;
    if (encryption != TDS_ENCRYPT_ON && encryption != TDS_ENCRYPT_REQUIRED)
        return failure(r, BQL_LOST, "tls", "SQL Server did not agree to encrypt this connection.");
    TlsTransport *transport;
    BIO *bio = tls_transport(c->wire.fd, &transport);
    if (!wire_encrypt_tds(&c->wire, s, r, bio, pin)) return false;
    transport->framed = false;
    return true;
}

static int64_t millis(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (int64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

static bool nonblocking(int fd) {
    int flags = fcntl(fd, F_GETFL);
    return flags >= 0 && fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

static bool wait_socket(SqlServer *c, short events, int64_t until, bool interrupt) {
    struct pollfd fds[] = { { .fd = c->wire.fd, .events = events }, { .fd = c->wake[0], .events = POLLIN } };
    for (;;) {
        int64_t left = until ? until - millis() : -1;
        if (until && left <= 0) return false;
        int ready = poll(fds, interrupt ? 2 : 1, (int)left);
        if (ready >= 0) return ready != 0;
        if (errno != EINTR) return false;
    }
}

static bool signalled(SqlServer *c) {
    char buf[64];
    ssize_t n;
    do n = read(c->wake[0], buf, sizeof buf); while (n < 0 && errno == EINTR);
    return n > 0;
}

static bool send_bytes(void *arg, const void *data, size_t len) {
    SqlServer *c = arg;
    const char *p = data;
    int64_t until = c->attended ? c->attention_until : c->patient ? 0 : millis() + (c->stopping ? STOP_TIMEOUT : IO_TIMEOUT);
    while (len) {
        size_t sent = 0;
        ERR_clear_error();
        int ok = SSL_write_ex(c->wire.ssl, p, len, &sent);
        if (ok == 1 && sent) { p += sent; len -= sent; continue; }
        int why = SSL_get_error(c->wire.ssl, ok);
        if (why != SSL_ERROR_WANT_READ && why != SSL_ERROR_WANT_WRITE) return false;
        // A message cannot be stopped in its middle, so whoever stops one that nobody takes gives up the connection.
        if (c->patient && signalled(c)) { c->attended = true; return false; }
        if (!wait_socket(c, why == SSL_ERROR_WANT_WRITE ? POLLOUT : POLLIN, until, c->patient)) return false;
    }
    return true;
}

static bool attention(SqlServer *c) {
    c->attended = true;
    c->attention_until = millis() + (c->loading ? STOP_TIMEOUT : IO_TIMEOUT);
    return tds_send(send_bytes, c, c->packet_size, TDS_ATTENTION, NULL, 0);
}

// The session thread owns OpenSSL. The cancel thread only wakes it, so Attention can safely share the TLS stream.
static bool take_bytes(void *arg, void *out, size_t len) {
    SqlServer *c = arg;
    char *p = out;
    // Signing in has one time for all of it, however little the server sends at once.
    int64_t login_until = c->ready ? 0 : c->login_until;
    short wants = POLLIN;
    // A server that never ends its answer cannot put off the end of the wait either.
    if ((c->attended || !c->ready) && millis() > (c->attended ? c->attention_until : login_until)) return false;
    while (len) {
        size_t here = c->had - c->at;
        if (here) {
            if (here > len) here = len;
            memcpy(p, c->inbox + c->at, here);
            c->at += here;
            p += here;
            len -= here;
            continue;
        }
        // It is only asked when the next bytes have to come from the network.
        bool interrupt = c->interruptible && !c->attended && wants == POLLIN && !SSL_pending(c->wire.ssl);
        if (interrupt && signalled(c) && !attention(c)) return false;
        size_t got = 0;
        ERR_clear_error();
        // Whatever is longer than the inbox goes straight to where it belongs.
        bool straight = len >= sizeof c->inbox;
        int ok = SSL_read_ex(c->wire.ssl, straight ? p : (char *)c->inbox, straight ? len : sizeof c->inbox, &got);
        if (ok == 1 && got) {
            wants = POLLIN;
            if (straight) { p += got; len -= got; }
            else { c->at = 0; c->had = got; }
            continue;
        }
        int why = SSL_get_error(c->wire.ssl, ok);
        if (why != SSL_ERROR_WANT_READ && why != SSL_ERROR_WANT_WRITE) return false;
        wants = why == SSL_ERROR_WANT_WRITE ? POLLOUT : POLLIN;
        if (!wait_socket(c, wants, c->attended ? c->attention_until : login_until,
                         c->interruptible && !c->attended && wants == POLLIN)) return false;
    }
    return true;
}

static bool envchange(SqlServer *c, TdsRead *r) {
    unsigned type = (unsigned)tds_read(r, 1);
    if (type == 4) { // Packet size: character counts, not byte counts
        size_t n = (size_t)tds_read(r, 1);
        char *size = tds_string(r, n);
        char *end;
        unsigned long bytes = strtoul(size, &end, 10);
        bool good = *size && !*end && bytes >= 512 && bytes <= TDS_MAX_PACKET;
        free(size);
        if (!good) return false;
        c->packet_size = (size_t)bytes;
    } else if (type == 7) {
        // The server may also take the collation back, and then it says nothing.
        uint64_t n = tds_read(r, 1);
        if (n != 0 && (n != 5 || !tds_take(r, c->collation, 5))) return false;
    } else if (type == 20) {
        tds_read(r, 2);
        unsigned protocol = (unsigned)tds_read(r, 1), port = (unsigned)tds_read(r, 2);
        size_t n = (size_t)tds_read(r, 2);
        if (r->bad || protocol != 0 || !port || !n || n > 253) return false;
        free(c->next_host);
        c->next_host = tds_string(r, n);
        c->next_port = port;
        // A name of a computer, and nothing that could mean a file or a setting here.
        for (const char *p = c->next_host; *p; p++) if (!isalnum((unsigned char)*p) && !strchr(".-_:", *p)) return false;
        return !r->bad && *c->next_host;
    } else if (type == 8 || type == 11) {
        if (tds_read(r, 1) != 8) return false;
        c->transaction = tds_read(r, 8);
    } else if (type == 9 || type == 10 || type == 12 || type == 17) {
        c->transaction = 0;
    }
    return !r->bad;
}

static uint32_t line_position(const char *sql, uint64_t line) {
    if (!sql || !line) return 0;
    uint32_t position = 1;
    for (const unsigned char *p = (const unsigned char *)sql; *p && line > 1; p++) {
        if ((*p & 0xc0) != 0x80) position++;
        if (*p == '\n') line--;
    }
    return line == 1 ? position : 0;
}

// What went wrong inside .NET comes with a stack. One sentence of it is for people.
static char *for_people(uint32_t n, char *message) {
    char *at = n == 6522 && message ? strstr(message, "Exception: ") : NULL;
    if (!at) return message;
    at += 11;
    char *text = at + strspn(at, "0123456789");
    if (text > at && !strncmp(text, ": ", 2)) at = text + 2;
    memmove(message, at, strlen(at) + 1);
    message[strcspn(message, "\r\n")] = 0;
    return message;
}

static bool server_message(Session *s, Result *r, const char *sql, TdsRead *in, bool error, bool login, bool *fatal) {
    uint32_t n = (uint32_t)tds_read(in, 4);
    tds_read(in, 1); // State
    unsigned severity = (unsigned)tds_read(in, 1);
    size_t units = (size_t)tds_read(in, 2);
    char *message = for_people(n, tds_string(in, units));
    size_t server = (size_t)tds_read(in, 1);
    tds_take(in, NULL, server * 2);
    size_t procedure = (size_t)tds_read(in, 1);
    tds_take(in, NULL, procedure * 2);
    uint64_t line = tds_read(in, 4);
    // A backup and a restore say how many percent they have done.
    if (!in->bad && !error && n == 3211) s->seen_rows = strtoull(message + strcspn(message, "0123456789"), NULL, 10);
    else if (!in->bad && error) {
        if (r->status == BQL_OK) {
            char code[16];
            snprintf(code, sizeof code, "%" PRIu32, n);
            failure(r, BQL_ERROR, login && (n == 18456 || n == 18452) ? "password" : code, message);
            if (!procedure) r->position = line_position(sql, line);
        } else session_note(s, 'w', message);
        if (severity >= 20) *fatal = true;
    } else if (!in->bad && !(login && (n == 5701 || n == 5703)) && !(s->conn && ((SqlServer *)s->conn)->quiet)) session_note(s, severity > 0 ? 'w' : 'i', message); // Every login names its database and language.
    free(message);
    return !in->bad;
}

typedef struct {
    size_t from, len;
    bool null, raw;
} CellValue;

typedef struct {
    TdsColumn *cols;
    CellValue *cells;
    uint32_t count;
    Buf bytes, text, row;
} RowSet;

static bool metadata(TdsRead *in, RowSet *rows, Result *r) {
    uint32_t count = (uint32_t)tds_read(in, 2);
    if (in->bad || count == 0xffff || count > 4096) return false;
    free(rows->cols);
    free(rows->cells);
    rows->cols = calloc(count ? count : 1, sizeof *rows->cols);
    rows->cells = calloc(count ? count : 1, sizeof *rows->cells);
    if (!rows->cols || !rows->cells) abort();
    rows->count = count;
    if (r) result_columns(r, count);
    for (uint32_t i = 0; i < count; i++) {
        uint64_t user_type = tds_read(in, 4);
        unsigned flags = (unsigned)tds_read(in, 2);
        TdsColumn *col = &rows->cols[i];
        if ((flags & 0x0800) || !tds_type(in, col) || (col->length == TDS_LOB && !tds_table_name(in))) return false;
        size_t units = (size_t)tds_read(in, 1);
        char *name = tds_string(in, units);
        if (r) {
            r->names[i] = name;
            const char *type = tds_type_name(col);
            char sized[32];
            if (user_type == 0x50 && col->type == 0xad) type = "binary(8)"; // rowversion
            if (r->flow && col->precision) {
                snprintf(sized, sizeof sized, "%s(%u,%u)", type, col->precision, col->scale);
                type = sized;
            }
            r->types[i] = copy_text(type);
            r->type_ids[i] = col->type;
        } else free(name);
        if (in->bad) return false;
    }
    return true;
}

static bool row(TdsRead *in, RowSet *rows, Result *r, uint64_t max_rows, bool nbc) {
    if (!rows->count) return false;
    uint8_t bitmap[4096 / 8] = { 0 };
    if (nbc && !tds_take(in, bitmap, (rows->count + 7) / 8)) return false;
    if (r && max_rows && r->rows >= max_rows) r->truncated = true;
    bool keep = r && !r->truncated && r->status == BQL_OK;
    rows->row.len = 0;
    for (uint32_t i = 0; i < rows->count; i++) {
        CellValue *cell = &rows->cells[i];
        *cell = (CellValue){ .from = rows->row.len };
        if (bitmap[i / 8] & (1u << (i % 8))) { cell->null = true; continue; }
        bool large;
        if (!tds_value(in, &rows->cols[i], &rows->bytes, &cell->null, keep, &large)) return false;
        if (!keep || cell->null) continue;
        if (!large && !tds_display(&rows->cols[i], &rows->bytes, &rows->text, &cell->raw)) return false;
        if (large || rows->text.len > ROW_LIMIT - rows->row.len) {
            r->truncated = true;
            if (r->flow) failure(r, BQL_ERROR, "size", "A SQL Server row is too large to export.");
            keep = false;
            continue;
        }
        cell->len = rows->text.len;
        tds_add(&rows->row, rows->text.data, cell->len);
    }
    if (keep) for (uint32_t i = 0; i < rows->count; i++) {
        const CellValue *cell = &rows->cells[i];
        r->raw = cell->raw;
        result_value(r, cell->len ? rows->row.data + cell->from : "", cell->len, cell->null);
    }
    return true;
}

static bool return_value(TdsRead *in) {
    tds_read(in, 2); // Ordinal
    size_t units = (size_t)tds_read(in, 1);
    tds_take(in, NULL, units * 2 + 7); // Name, status, user type and flags
    TdsColumn c;
    Buf ignored = { 0 };
    bool null, large;
    return tds_type(in, &c) && tds_value(in, &c, &ignored, &null, false, &large);
}

static bool response(Session *s, SqlServer *c, Request *q, Result *r, const char *sql, uint32_t index, bool login) {
    TdsPackets packets = { .take = take_bytes, .arg = c, .type = TDS_REPLY };
    TdsRead in = { .take = tds_payload, .arg = &packets };
    RowSet rows = { 0 };
    Buf token = { 0 };
    bool got_login = false, got_done = false, got_attention = false, ok = true, fatal = false, described = false;
    bool show = false;
    c->counted = false;
    while (ok) {
        if (!tds_available(&packets)) {
            if (!packets.bad && c->attended && !got_attention) { packets.end = false; continue; }
            break;
        }
        uint8_t kind = (uint8_t)tds_read(&in, 1);
        switch (kind) {
            case 0x81: // COLMETADATA
                show = q && !c->attended && r->status == BQL_OK;
                // What BloodQL asks for itself in several parts that look alike is one answer.
                if (show && described && q->flags & BQL_OURS && !r->flow) {
                    ok = metadata(&in, &rows, NULL) && rows.count == r->columns;
                    break;
                }
                if (show && described) {
                    if (r->flow) { failure(r, BQL_ERROR, NULL, "Export needs one SQL Server result set."); show = false; }
                    else if (q->flags & BQL_EACH && !c->measuring) result_more(s, q, r, index);
                }
                ok = metadata(&in, &rows, show ? r : NULL);
                // Measured statements send their rows first. Only the plan behind them is wanted.
                if (show && c->measuring) show = r->columns == 1 && r->names[0] && strstr(r->names[0], "XML Showplan");
                described = true;
                break;
            case 0xd1: case 0xd2: // ROW and NBCROW
                ok = row(&in, &rows, show && !c->attended ? r : NULL, q ? q->max_rows : 0, kind == 0xd2);
                if (show && s->listens && !r->flow) s->seen_rows = r->rows;
                // Only reading may be cut short. In a transaction a stop could take back what is open, unless all of it goes back anyway.
                if (ok && show && r->truncated && !r->flow && q->flags & BQL_READ_ONLY && c->interruptible && !c->several && !c->attended && (!c->transaction || q->flags & BQL_TRIAL)) {
                    c->enough = true;
                    ok = attention(c);
                }
                break;
            case 0xfd: case 0xfe: case 0xff: { // DONE, DONEPROC, DONEINPROC
                unsigned status = (unsigned)tds_read(&in, 2);
                tds_read(&in, 2); // Current command
                uint64_t count = tds_read(&in, 8);
                if (status & 0x10) { r->affected = count; c->counted = true; }
                if (status & 0x20) got_attention = true;
                if (status & 0x100) fatal = true;
                if ((status & 0x102) && !c->attended && r->status == BQL_OK) failure(r, BQL_ERROR, NULL, "SQL Server could not complete this statement.");
                got_done = (status & 1) == 0;
                break;
            }
            case 0xaa: case 0xab: case 0xad: case 0xe3: { // ERROR, INFO, LOGINACK, ENVCHANGE
                size_t n = (size_t)tds_read(&in, 2);
                tds_reserve(&token, n);
                if (!tds_take(&in, token.data, n)) { ok = false; break; }
                TdsMemory m = { token.data ? (const uint8_t *)token.data : NULL, n };
                TdsRead field = { .take = tds_memory, .arg = &m };
                if (kind == 0xe3) ok = envchange(c, &field);
                else if (kind == 0xad) {
                    tds_read(&field, 1);
                    uint32_t version = (uint32_t)tds_read(&field, 4);
                    got_login = version == 0x04000074 || (c->strict && version == 0x00000008);
                    if (!field.bad && !got_login) failure(r, BQL_ERROR, "tds", "This connection requires a SQL Server that supports TDS 7.4.");
                } else ok = server_message(s, r, sql, &field, kind == 0xaa && !c->enough, login, &fatal);
                ok = ok && !field.bad;
                break;
            }
            case 0xa4: case 0xa5: case 0xa9: case 0xe2: { // TABNAME, COLINFO, ORDER, CAPABILITY
                size_t n = (size_t)tds_read(&in, 2);
                ok = tds_take(&in, NULL, n);
                break;
            }
            case 0xed: { // SSPI
                size_t n = (size_t)tds_read(&in, 2);
                if (!login || !n) { ok = false; break; }
                c->asks.len = 0;
                tds_reserve(&c->asks, n);
                ok = tds_take(&in, c->asks.data, n);
                c->asks.len = n;
                c->asks_more = true;
                break;
            }
            case 0xae: // FEATUREEXTACK
                for (unsigned feature; login && !in.bad && (feature = (unsigned)tds_read(&in, 1)) != 0xff;) tds_take(&in, NULL, (size_t)tds_read(&in, 4));
                ok = login;
                break;
            case 0x79: ok = tds_take(&in, NULL, 4); break; // RETURNSTATUS
            case 0xac: ok = return_value(&in); break;
            case 0xe4: { // SESSIONSTATE
                size_t n = (size_t)tds_read(&in, 4);
                ok = tds_take(&in, NULL, n);
                break;
            }
            default: ok = false; break;
        }
        ok = ok && !in.bad;
    }
    c->spid = packets.spid;
    free(rows.cols);
    free(rows.cells);
    free(rows.bytes.data);
    free(rows.text.data);
    free(rows.row.data);
    free(token.data);
    // It wants to know more before it says anything about the sign-in.
    if (ok && !packets.bad && !got_done && c->asks_more && r->status == BQL_OK) return true;
    c->asks_more = false;
    if (!ok || packets.bad || !got_done) return bad_reply(c, r);
    if (fatal) c->dead = true;
    if (login && c->next_host && r->status == BQL_OK) return true;
    if (c->enough) return r->status == BQL_OK;
    if (c->attended || got_attention) return failure(r, BQL_CANCELLED, NULL, "The SQL Server query was stopped.");
    if (login && !got_login && r->status == BQL_OK) return bad_reply(c, r);
    return r->status == BQL_OK;
}

static void hang_up(SqlServer *c) {
    if (!c) return;
    wire_close(&c->wire);
    if (c->wake[0] >= 0) close(c->wake[0]);
    if (c->wake[1] >= 0) close(c->wake[1]);
    free(c->next_host);
    free(c->asks.data);
    free(c->rows);
    free(c);
}

static bool setup(Session *s, SqlServer *c, Result *r) {
    // These settings also allow DML on indexed views and indexes over computed columns.
    Statement st = { .sql = "SET QUOTED_IDENTIFIER ON; SET ANSI_NULLS ON; SET ANSI_PADDING ON; SET ANSI_WARNINGS ON; "
                            "SET ARITHABORT ON; SET CONCAT_NULL_YIELDS_NULL ON; SET NUMERIC_ROUNDABORT OFF; "
                            // An administrator can turn these on for every login.
                            "SET NOCOUNT OFF; SET IMPLICIT_TRANSACTIONS OFF;",
                     .expected = -1 };
    Buf message = { 0 };
    bool sent = tds_query(&message, &st, 0, c->collation, false) &&
                tds_send(send_bytes, c, c->packet_size, TDS_BATCH, message.data, message.len);
    free(message.data);
    return sent ? response(s, c, NULL, r, st.sql, 0, false) : bad_reply(c, r);
}

// One try to sign in. It says whether that worked, and `c` stays either way so that whoever asked can see why not.
static bool sign_in(Session *s, SqlServer *c, Result *r, const char *pin) {
    if (!wire_open(&c->wire, s, "1433", r)) return false;
    if (c->strict && !wire_encrypt_strict(&c->wire, s, r, pin)) return false;
    char *user = wire_setting(s->target, "user", "");
    const char *password = s->password ? s->password : "";
    SignIn kind = sign_in_kind(user, password);
    if (!prelogin(c, s, r, pin, kind == SIGN_TOKEN)) { free(user); return false; }
    if (pipe(c->wake) != 0 || !nonblocking(c->wake[0]) || !nonblocking(c->wake[1]) || !nonblocking(c->wire.fd) ||
        fcntl(c->wake[0], F_SETFD, FD_CLOEXEC) < 0 || fcntl(c->wake[1], F_SETFD, FD_CLOEXEC) < 0) {
        free(user);
        return failure(r, BQL_LOST, NULL, "Could not prepare the SQL Server connection for requests.");
    }
    char *host = wire_host(s), *port = wire_port(s, "1433"), *db = wire_setting(s->target, "dbname", ""), why[900];
    Buf login = { 0 }, proof = { 0 };
    c->login_until = millis() + 2 * IO_TIMEOUT;
    // It never moves, so that no piece of a password stays behind.
    tds_reserve(&login, 8192 + 2 * strlen(password));
    bool windows = kind == SIGN_WINDOWS || kind == SIGN_TICKET, ok = true;
    Proof *person = windows ? proof_new(kind, host, port, user, password) : NULL;
    if (kind == SIGN_LOGIN && !*user) ok = failure(r, BQL_ERROR, "password", "Enter the SQL Server login. Without a user and a password it signs in with the Kerberos ticket of this computer.");
    else if (person && !proof_next(person, NULL, &proof, why, sizeof why)) ok = failure(r, BQL_ERROR, "password", why);
    else {
        TdsLogin who = { .strict = c->strict, .host = host, .user = user, .password = password, .database = db, .pid = (uint32_t)getpid(),
                         .proof = person ? &proof : NULL, .token = kind == SIGN_TOKEN ? password : NULL, .agreed = c->takes_token };
        ok = tds_login(&login, &who);
        if (!ok) failure(r, BQL_ERROR, NULL, "A SQL Server login value is too long or is not valid UTF-8.");
        else if (!tds_send(send_bytes, c, c->packet_size, TDS_LOGIN, login.data, login.len)) ok = bad_reply(c, r);
    }
    free(host);
    free(port);
    free(user);
    free(db);
    if (login.data) OPENSSL_cleanse(login.data, login.cap);
    free(login.data);
    ok = ok && response(s, c, NULL, r, NULL, 0, true);
    while (ok && c->asks_more) {
        c->asks_more = false;
        proof.len = 0;
        if (!person) ok = bad_reply(c, r);
        else if (!proof_next(person, &c->asks, &proof, why, sizeof why)) ok = failure(r, BQL_ERROR, "password", why);
        else if (!tds_send(send_bytes, c, c->packet_size, TDS_PROOF, proof.data, proof.len)) ok = bad_reply(c, r);
        else ok = response(s, c, NULL, r, NULL, 0, true);
    }
    proof_free(person);
    free(proof.data);
    return ok && (c->next_host || setup(s, c, r));
}

static SqlServer *newcomer(bool strict) {
    SqlServer *c = calloc(1, sizeof *c);
    if (!c) abort();
    c->wire.fd = c->wake[0] = c->wake[1] = -1;
    c->packet_size = TDS_INITIAL_PACKET;
    c->strict = strict;
    return c;
}

static void move_to(Session *s, char *host, char *port) {
    free(s->moved_host);
    free(s->moved_port);
    s->moved_host = host;
    s->moved_port = port;
}

// A computer can have several SQL Servers, each with a name and a port of its own. The one that listens on UDP port 1434
// there knows which port belongs to which name.
static bool find_instance(Session *s, Result *r) {
    char *whole = wire_setting(s->target, "host", ""), *port = wire_setting(s->target, "port", ""), *name = strchr(whole, '\\'), text[900];
    bool ok = true;
    if (!name || *port || !*++name || !strcasecmp(name, "MSSQLSERVER")) goto done;
    char *host = whole;
    name[-1] = 0;
    if (tunnel_wanted(s)) {
        snprintf(text, sizeof text, "The port of the instance %s cannot be asked for through a tunnel. Enter it beside the host.", name);
        ok = failure(r, BQL_ERROR, "instance", text);
        goto done;
    }
    struct addrinfo want = { .ai_socktype = SOCK_DGRAM }, *all = NULL;
    int bad = getaddrinfo(*host ? host : "localhost", "1434", &want, &all);
    if (bad) {
        snprintf(text, sizeof text, "Could not find the server %s. %s.", host, gai_strerror(bad));
        ok = failure(r, BQL_LOST, NULL, text);
        goto done;
    }
    struct pollfd lines[8];
    nfds_t open = 0;
    for (struct addrinfo *a = all; a && open < 8; a = a->ai_next) {
        int fd = socket(a->ai_family, SOCK_DGRAM, 0);
        if (fd >= 0 && fcntl(fd, F_SETFD, FD_CLOEXEC) == 0 && connect(fd, a->ai_addr, a->ai_addrlen) == 0) lines[open++] = (struct pollfd){ .fd = fd, .events = POLLIN };
        else if (fd >= 0) close(fd);
    }
    freeaddrinfo(all);
    char found[8] = "";
    bool answered = false;
    size_t len = strlen(name);
    // What is lost on the way is not sent again by itself, so it is asked four times in all.
    for (int again = 0; again < 4 && !*found && !answered && !s->cancelled; again++) {
        char ask[260] = { 4 };
        memcpy(ask + 1, name, len < sizeof ask - 2 ? len : sizeof ask - 2);
        for (nfds_t i = 0; i < open; i++) if (send(lines[i].fd, ask, (len < sizeof ask - 2 ? len : sizeof ask - 2) + 2, MSG_NOSIGNAL) < 0) {}
        int64_t until = millis() + 700;
        for (int64_t left; !*found && !answered && (left = until - millis()) > 0;) {
            if (poll(lines, open, (int)left) <= 0) break;
            for (nfds_t i = 0; i < open; i++) {
                if (!lines[i].revents) continue;
                char said[4096];
                ssize_t got = recv(lines[i].fd, said, sizeof said - 1, MSG_DONTWAIT);
                // Nobody listens there, which an address may say of itself while the other one still answers.
                if (got < 0) { if (errno == ECONNREFUSED) { close(lines[i].fd); lines[i--] = lines[--open]; } continue; }
                if (got < 4 || said[0] != 5) continue;
                said[got] = 0;
                answered = true;
                // Such as `ServerName;DB;InstanceName;SHOP;IsClustered;No;Version;16.0;tcp;50123;;`
                for (char *at = said + 3, *next; *at; at = next) {
                    char *value = at + strcspn(at, ";");
                    if (!*value) break;
                    *value++ = 0;
                    next = value + strcspn(value, ";");
                    if (*next) *next++ = 0;
                    unsigned long number = strcmp(at, "tcp") ? 0 : strtoul(value, NULL, 10);
                    if (number && number < 65536) snprintf(found, sizeof found, "%lu", number);
                }
            }
        }
        if (!open) break;
    }
    for (nfds_t i = 0; i < open; i++) close(lines[i].fd);
    if (*found) move_to(s, NULL, copy_text(found));
    else {
        snprintf(text, sizeof text, answered ? "The instance %2$s on %1$s takes no connections over the network. TCP/IP is turned on in SQL Server Configuration Manager."
                                            : "%s did not say which port the instance %s has. Start SQL Server Browser there, or enter the port.", *host ? host : "localhost", name);
        ok = failure(r, s->cancelled ? BQL_CANCELLED : BQL_LOST, "instance", text);
    }
done:
    free(whole);
    free(port);
    return ok;
}

static bool sqlserver_open(Session *s, Result *r) {
    char *pin;
    if (!wire_server_pin(s->target, &pin)) return failure(r, BQL_ERROR, NULL, "The SQL Server connection settings are invalid.");
    char *mode = wire_setting(s->target, "sslmode", "verify-full");
    bool valid = !strcmp(mode, "require") || !strcmp(mode, "verify-ca") || !strcmp(mode, "verify-full");
    free(mode);
    if (!valid) { free(pin); return failure(r, BQL_ERROR, "tls", "SQL Server connections require TLS. Choose Require, Verify CA or Verify Full."); }
    // Every connection begins at the address a person wrote.
    move_to(s, NULL, NULL);
    if (!find_instance(s, r)) { free(pin); return false; }
    bool strict = false, ok;
    SqlServer *c;
    for (int moves = 0;;) {
        c = newcomer(strict);
        ok = sign_in(s, c, r, pin);
        // A server that wants everything encrypted hangs up on a greeting that is not.
        if (!ok && c->silent && !strict && !s->cancelled) {
            Result again = { 0 };
            hang_up(c);
            c = newcomer(true);
            ok = sign_in(s, c, &again, pin);
            // Whether it is such a server at all shows in the handshake. If not, the first answer is the one to tell.
            bool its = ok || (again.code && strcmp(again.code, "tls") != 0) || (c->wire.ssl && SSL_is_init_finished(c->wire.ssl));
            if (its) {
                result_forget(r);
                r->status = again.status;
                r->error = again.error;
                r->code = again.code;
                r->hint = again.hint;
                again.error = again.code = again.hint = NULL;
                strict = true;
            }
            result_forget(&again);
        }
        if (!ok || !c->next_host) break;
        // Azure and availability groups send on to the server that has the database. That one does not send on again.
        if (++moves > 2) { ok = failure(r, BQL_ERROR, "tds", "SQL Server sends this connection from one address to the next and never arrives."); break; }
        char port[8];
        snprintf(port, sizeof port, "%u", c->next_port);
        move_to(s, copy_text(c->next_host), copy_text(port));
        hang_up(c);
        strict = false;
    }
    free(pin);
    if (!ok) { hang_up(c); return false; }
    c->ready = true;
    pthread_mutex_lock(&s->lock);
    s->conn = c;
    s->number = c->spid;
    pthread_mutex_unlock(&s->lock);
    return true;
}

static void sqlserver_close(Session *s) {
    pthread_mutex_lock(&s->lock);
    SqlServer *c = s->conn;
    s->conn = NULL;
    pthread_mutex_unlock(&s->lock);
    hang_up(c);
}

static void sqlserver_cancel(Session *s) {
    SqlServer *c = s->conn;
    ssize_t sent;
    do sent = write(c->wake[1], "!", 1); while (sent < 0 && errno == EINTR);
}

static void sqlserver_cut(Session *s) {
    SqlServer *c = s->conn;
    wire_stop(&c->wire);
    tunnel_dead(c->wire.tunnel);
}

static bool cancelled(Session *s) {
    pthread_mutex_lock(&s->lock);
    bool stop = s->cancelled;
    if (!stop) while (signalled(s->conn)) {}
    pthread_mutex_unlock(&s->lock);
    return stop;
}

// Whether a batch can give more than one set of rows. Then all of the first one has to pass by before the next begins.
static bool gives_several(const char *sql) {
    static const char *const joins[] = { "union", "all", "except", "intersect", NULL };
    static const char *const runs[] = { "exec", "execute", "while", NULL };
    Piece one, before = { .from = "", .kind = ';' };
    int deep = 0, found = 0;
    while (tsql_next(&sql, &one)) {
        if (one.kind == '(') deep++;
        else if (one.kind == ')') deep--;
        else if (!deep && piece_in(&one, runs)) return true;
        else if (!deep && piece_is(&one, "select") && !piece_in(&before, joins) && ++found > 1) return true;
        before = one;
    }
    return false;
}

static const char FREELY[] = "set transaction isolation level read uncommitted; ", IMPATIENT[] = "set lock_timeout 500; ",
    // Many new tables make the server count its own lists again, and then it thinks about a long question for seconds.
    KEPT[] = "\noption (keepfixed plan)";
// A list of what is in the database that BloodQL reads for itself.
static bool of_catalogue(const Request *q, const Statement *st) {
    return q && q->flags & (BQL_OURS | BQL_LOOKS) && q->flags & BQL_READ_ONLY && strstr(st->sql, "sys.");
}

// What takes long because of a lock can be written as `/*[*/this/*|that]*/`, and then `that` is taken when `this` has to
// wait. Until then it is a comment.
static char *other_words(const char *sql) {
    char *out = copy_text(sql), *to = out;
    for (const char *p = out; *p;) {
        if (!strncmp(p, "/*[*/", 5)) { memcpy(to, "/*[", 3); to += 3; p += 5; }
        else if (!strncmp(p, "/*|", 3)) { memcpy(to, "*/", 2); to += 2; p += 3; }
        else if (!strncmp(p, "]*/", 3)) p += 3;
        else *to++ = *p++;
    }
    *to = 0;
    return out;
}

static bool execute(Session *s, Request *q, const Statement *st, Result *r, uint32_t i, bool interruptible) {
    SqlServer *c = s->conn;
    if (c->dead) return bad_reply(c, r);
    if (interruptible && cancelled(s)) return failure(r, BQL_CANCELLED, NULL, "The SQL Server query was stopped.");
    Buf message = { 0 }, free_of_locks = { 0 };
    Statement asked = *st;
    // Somebody who makes a table in a transaction that stays open would hold up every list until the end of it. What is set
    // inside of a statement that is sent apart is over with it, so nothing else on this session reads this way.
    c->quiet = of_catalogue(q, st);
    if (c->quiet) {
        buf_add(&free_of_locks, FREELY, strlen(FREELY));
        // With XACT_ABORT a wait that is given up would take back what somebody has open here.
        if (strstr(st->sql, "/*[*/") && !c->transaction && !c->waited) buf_add(&free_of_locks, IMPATIENT, strlen(IMPATIENT));
        char *words = c->waited ? other_words(st->sql) : NULL;
        buf_add(&free_of_locks, words ? words : st->sql, strlen(words ? words : st->sql));
        free(words);
        const char *first = over_space(st->sql, 't');
        bool keeps = (!strncmp(first, "with ", 5) || !strncmp(first, "select ", 7)) && !strstr(st->sql, "option (");
        buf_add(&free_of_locks, keeps ? KEPT : "", keeps ? sizeof KEPT : 1);
        asked.sql = free_of_locks.data;
    }
    bool built = tds_query(&message, &asked, c->transaction, c->collation, c->quiet);
    free(free_of_locks.data);
    c->attended = c->enough = false;
    c->interruptible = interruptible;
    c->several = q && q->flags & BQL_EACH && gives_several(st->sql);
    r->affected = 0;
    bool sent = built && tds_send(send_bytes, c, c->packet_size, st->params || c->quiet ? TDS_RPC : TDS_BATCH, message.data, message.len);
    free(message.data);
    if (!built) return failure(r, BQL_ERROR, NULL, "The SQL or its parameters exceed SQL Server's limits or contain invalid UTF-8.");
    if (!sent) return bad_reply(c, r);
    bool ok = response(s, c, q, r, st->sql, i, false);
    // Half a list is none, and without rows it can be asked for again.
    if (!ok && q && q->flags & BQL_OURS && !r->flow && r->rows) result_columns(r, 0);
    if (ok && q) {
        const char *p = over_space(st->sql, 't');
        size_t n = 0;
        char command[32];
        while (n < sizeof command - 1 && isalpha((unsigned char)p[n])) { command[n] = (char)toupper((unsigned char)p[n]); n++; }
        command[n] = 0;
        free(r->command);
        r->command = copy_text(command);
        if (!c->counted && r->columns) r->affected = r->rows;
    }
    return ok;
}

// Whether the statement only wants the plan of what stands behind it, which `rest` then points at.
typedef enum { RUNS, PLANS, MEASURES } Wish;
static Wish wish(const char *sql, const char **rest) {
    const char *at = sql;
    Piece one;
    Wish found = RUNS;
    *rest = sql;
    if (!tsql_next(&at, &one) || !piece_is(&one, "set") || !tsql_next(&at, &one)) return RUNS;
    if (piece_is(&one, "showplan_xml")) found = PLANS;
    else if (piece_is(&one, "statistics") && tsql_next(&at, &one) && piece_is(&one, "xml")) found = MEASURES;
    if (!found || !tsql_next(&at, &one) || !piece_is(&one, "on") || !tsql_next(&at, &one) || one.kind != ';' || !*over_space(at, 't')) return RUNS;
    *rest = at;
    return found;
}

static bool simple(Session *s, Result *out, const char *sql) {
    Result *r = result_new();
    Statement st = { .sql = sql, .expected = -1 };
    bool ok = execute(s, NULL, &st, r, 0, false);
    if (!ok && out) {
        failure(out, r->status, r->code, r->error);
        out->position = r->position;
    }
    result_drop(r);
    return ok;
}

// How long this session waits for a lock. It is all that a connection which only reads may set for itself when it opens.
static bool lock_timeout(const char *sql) {
    Piece one;
    if (!tsql_next(&sql, &one) || !piece_is(&one, "set") || !tsql_next(&sql, &one) || !piece_is(&one, "lock_timeout")) return false;
    if (!tsql_next(&sql, &one) || one.kind != '0') return false;
    for (size_t i = 0; i < one.len; i++) if (!isdigit((unsigned char)one.from[i])) return false;
    return !tsql_next(&sql, &one) || (one.kind == ';' && !tsql_next(&sql, &one));
}

static bool permitted(const Session *s, const Request *q, const Statement *st, Result *r) {
    if (!(q->flags & BQL_READ_ONLY) || (s->starting && lock_timeout(st->sql))) return true;
    const char *rest;
    const char *why = NULL;
    if (wish(st->sql, &rest) == PLANS) return !(why = tsql_refuses(rest, true, false)) || failure(r, BQL_ERROR, "reading", why);
    if (q->flags & BQL_OURS) {
        // What BloodQL asks for itself may be several questions, and each of them has to be one that only reads.
        Piece one;
        for (const char *from = rest, *at = rest; !why && tsql_next(&at, &one);) {
            if (one.kind != ';') continue;
            char *part = strndup(from, (size_t)(one.from - from));
            if (!part) abort();
            why = tsql_refuses(part, false, true);
            free(part);
            from = rest = at;
        }
        if (why || !*over_space(rest, 't')) return !why || failure(r, BQL_ERROR, "reading", why);
    }
    why = tsql_refuses(rest, false, q->flags & BQL_OURS);
    return !why || failure(r, BQL_ERROR, "reading", why);
}

// The server only tells the plan of a batch that comes after the setting.
static bool explained(Session *s, Request *q, const Statement *st, Result *r, uint32_t i) {
    SqlServer *c = s->conn;
    const char *rest;
    Wish what = wish(st->sql, &rest);
    if (what == RUNS) return execute(s, q, st, r, i, true);
    if (!simple(s, r, what == PLANS ? "SET SHOWPLAN_XML ON" : "SET STATISTICS XML ON")) return false;
    Statement behind = *st;
    behind.sql = rest;
    c->measuring = true;
    bool ok = execute(s, q, &behind, r, i, true);
    c->measuring = false;
    if (r->position) r->position += (uint32_t)(rest - st->sql);
    // Everything after this would only be planned as well, so without it the connection is of no use.
    if (!c->dead && !simple(s, ok ? r : NULL, what == PLANS ? "SET SHOWPLAN_XML OFF" : "SET STATISTICS XML OFF")) { c->dead = true; wire_stop(&c->wire); return false; }
    return ok;
}

bool sqlserver_statement(Session *s, Request *q, const Statement *st, Result *r) {
    SqlServer *c = s->conn;
    if (!c) return failure(r, BQL_LOST, NULL, "The SQL Server connection is closed.");
    bool ok = permitted(s, q, st, r) && execute(s, q, st, r, 0, !controls(st->sql, 't'));
    s->open = !c->dead && c->transaction != 0;
    return ok;
}

// Rows follow the INSERT BULK that announced them, already in the form of the protocol. The server works on the first ones
// while the next are still being read, and its answer comes after the last.
bool sqlserver_rows(Session *s, const void *data, size_t len, bool last, Result *r) {
    SqlServer *c = s->conn;
    if (!c || c->dead) return failure(r, BQL_LOST, NULL, "The SQL Server connection is closed.");
    if (!c->rows) {
        c->rows = calloc(1, sizeof *c->rows);
        if (!c->rows) abort();
        c->attended = c->enough = false;
        c->interruptible = true;
        r->affected = 0;
    }
    c->patient = !s->cancelled;
    c->stopping = s->cancelled;
    bool ok = tds_more(c->rows, send_bytes, c, c->packet_size, TDS_BULK, data, len, last);
    c->patient = c->stopping = false;
    if (ok && !last) return true;
    free(c->rows);
    c->rows = NULL;
    c->loading = true;
    ok = ok ? response(s, c, NULL, r, NULL, 0, false) : bad_reply(c, r);
    c->loading = false;
    s->open = !c->dead && c->transaction != 0;
    return ok;
}

// A view, a trigger or a procedure takes the rest of its batch for its body, and none of that runs when it is made.
static bool makes_module(const char *sql) {
    static const char *const modules[] = { "procedure", "proc", "function", "trigger", "view", NULL };
    Piece one;
    while (tsql_next(&sql, &one) && one.kind == ';') {}
    if (!piece_is(&one, "create") && !piece_is(&one, "alter")) return false;
    tsql_next(&sql, &one);
    if (piece_is(&one, "or") && tsql_next(&sql, &one)) tsql_next(&sql, &one);
    return piece_in(&one, modules);
}

// Whether what EXEC runs is known to stay inside the transaction. `at` moves behind the name or the text.
static bool stays_inside(const char **at) {
    static const char *const known[] = { "sp_rename", "sp_addextendedproperty", "sp_updateextendedproperty", "sp_dropextendedproperty",
        "sp_refreshview", "sp_refreshsqlmodule", NULL };
    static const char *const elsewhere[] = { "at", "as", NULL };
    Piece one, then;
    if (!tsql_next(at, &one)) return false;
    if (one.kind == '(') {
        // One text that is written out can be read like any other SQL.
        if (tsql_next(at, &one) && piece_is(&one, "n")) tsql_next(at, &one);
        if (one.kind != 's' || !tsql_next(at, &then) || then.kind != ')') return false;
        const char *ahead = *at;
        tsql_next(&ahead, &then);
        if (piece_in(&then, elsewhere)) return false;
        char *sql = malloc(one.len + 1), *to = sql;
        if (!sql) abort();
        for (size_t i = 0; i < one.len; i++) { *to++ = one.from[i]; if (one.from[i] == '\'') i++; }
        *to = 0;
        bool fine = sqlserver_managed_sql(sql);
        free(sql);
        return fine;
    }
    const char *ahead = *at;
    if ((one.kind == 'w' || one.kind == 'n') && one.len == 3 && !strncasecmp(one.from, "sys", 3) && tsql_next(&ahead, &then) && then.kind == '.') {
        *at = ahead;
        tsql_next(at, &one);
        ahead = *at;
    }
    tsql_next(&ahead, &then);
    return (one.kind == 'w' || one.kind == 'n') && then.kind != '.' && named(one.from, one.len, known);
}

// A managed request owns the transaction boundary. Reject explicit boundaries even inside a batch or TRY block.
bool sqlserver_managed_sql(const char *sql) {
    static const char *const boundaries[] = { "commit", "rollback", "save", "implicit_transactions", NULL };
    static const char *const rights[] = { "grant", "deny", "revoke", "for", NULL };
    // Whatever else comes first is the name of a procedure, which runs without EXEC there.
    static const char *const starts[] = { "add", "alter", "backup", "begin", "break", "bulk", "checkpoint", "close", "continue", "create", "dbcc", "deallocate",
        "declare", "delete", "deny", "disable", "drop", "enable", "end", "exec", "execute", "fetch", "get", "goto", "grant", "if", "insert", "kill", "merge",
        "move", "open", "print", "raiserror", "readtext", "receive", "reconfigure", "restore", "return", "revert", "revoke", "select", "send", "set",
        "setuser", "shutdown", "throw", "truncate", "update", "updatetext", "use", "waitfor", "while", "with", "writetext", NULL };
    if (makes_module(sql)) return true;
    Piece one, before = { .from = "", .kind = ';' };
    const char *at = sql;
    while (tsql_next(&at, &one) && one.kind == ';') sql = at;
    if (one.kind == 'n' || (one.kind == 'w' && !named(one.from, one.len, starts) && !named(one.from, one.len, boundaries))) {
        // The name of a place to go to has a colon behind it.
        Piece then;
        if (!(tsql_next(&at, &then) && then.kind == ':') && !stays_inside(&sql)) return false;
    }
    while (tsql_next(&sql, &one)) {
        if (one.kind == '?' || piece_in(&one, boundaries)) return false;
        if (piece_is(&before, "begin") && begins_work(&one)) return false;
        // GRANT EXECUTE runs nothing.
        bool runs = (piece_is(&one, "exec") || piece_is(&one, "execute")) && before.kind != ',' && !piece_in(&before, rights);
        if (runs && !stays_inside(&sql)) return false;
        before = one;
    }
    return true;
}

static bool expected(SqlServer *c, const Statement *st, Result *r) {
    if (st->expected < 0 || (c->counted && r->affected == (uint64_t)st->expected)) return true;
    char why[200];
    if (c->counted) snprintf(why, sizeof why, "This would change %" PRIu64 " rows instead of %" PRId64 ". The row may have been changed or deleted by someone else.", r->affected, st->expected);
    else snprintf(why, sizeof why, "SQL Server did not report an affected row count. Turn SET NOCOUNT OFF before retrying this change.");
    return failure(r, BQL_ERROR, "conflict", why);
}

static void rollback(Session *s, Result *r, const char *sql) {
    SqlServer *c = s->conn;
    if (c->dead || !c->transaction || simple(s, r->status == BQL_OK ? r : NULL, sql)) return;
    // A transaction that can no longer be committed refuses to go back to a savepoint, so all of it goes.
    if (!c->dead && c->transaction) simple(s, NULL, "ROLLBACK TRANSACTION");
    if (c->dead || !c->transaction) return;
    c->dead = true;
    wire_stop(&c->wire);
}

static void attempt(Session *s, Request *q, Result *r) {
    SqlServer *c = s->conn;
    bool hand = (q->flags & BQL_HAND) != 0, read = (q->flags & BQL_READ_ONLY) != 0;
    bool trial = (q->flags & BQL_TRIAL) != 0;
    bool wrap = trial || (q->flags & BQL_ALL_OR_NOTHING);
    bool counts = false;
    for (uint32_t i = 0; i < q->statements; i++) if (q->list[i].expected >= 0) { counts = true; wrap |= !hand; }
    if (c->transaction && (!hand || wrap)) {
        failure(r, BQL_ERROR, NULL, "A transaction is open here. Commit it or roll it back first.");
        return;
    }
    for (uint32_t i = 0; i < q->statements; i++) {
        const Statement *st = &q->list[i];
        if (!permitted(s, q, st, r)) {
            r->failed_at = i;
            return;
        }
        const char *rest;
        if (wrap && wish(st->sql, &rest) != PLANS && !sqlserver_managed_sql(rest)) {
            failure(r, BQL_ERROR, NULL, "These statements run in one transaction, so none of them can run a procedure, commit or roll back. Run this one alone.");
            r->failed_at = i;
            return;
        }
    }
    // The session may have turned off the counts that say whether the right rows changed.
    if (counts && !simple(s, r, "SET NOCOUNT OFF")) return;
    if (wrap && (!simple(s, r, "BEGIN TRANSACTION") || !c->transaction)) {
        if (r->status == BQL_OK) failure(r, BQL_ERROR, "tds", "SQL Server did not open the requested transaction.");
        return;
    }
    if (!read) { s->stage = 1; if (wrap) s->xid = c->transaction; }
    bool ok = true;
    uint32_t i = 0;
    for (; i < q->statements; i++) {
        const Statement *st = &q->list[i];
        bool protect = hand && !wrap && !read && !controls(st->sql, 't');
        bool begin = protect && !c->transaction;
        if (protect && !simple(s, r, begin ? "BEGIN TRANSACTION" : "SAVE TRANSACTION bloodql_statement")) { ok = false; break; }
        uint64_t before = c->transaction;
        ok = explained(s, q, st, r, i) && expected(c, st, r);
        if (wrap && ok && c->transaction != before) ok = failure(r, BQL_ERROR, "transaction", "SQL Server ended the managed transaction while the statement was running.");
        if (protect && !ok) {
            rollback(s, r, begin ? "ROLLBACK TRANSACTION" : "ROLLBACK TRANSACTION bloodql_statement");
            // A deadlock, for one, takes back everything before it as well.
            if (before && !begin && !c->dead && !c->transaction && !r->hint) r->hint = copy_text("SQL Server took back the whole transaction, so nothing was kept that was not committed.");
        }
        s->open = !c->dead && !wrap && c->transaction != 0;
        if (!ok) break;
        result_step(s, q, r, i);
    }
    r->failed_at = ok ? 0 : i;
    if (wrap && !c->dead && c->transaction) {
        if (ok && cancelled(s)) ok = failure(r, BQL_CANCELLED, NULL, "The SQL Server query was stopped.");
        if (ok && !trial) {
            if (!read) s->stage = 2;
            ok = simple(s, r, "COMMIT TRANSACTION");
            if (ok && c->transaction) ok = failure(r, BQL_ERROR, "transaction", "SQL Server did not complete the managed transaction.");
        }
        if (trial || !ok) rollback(s, r, "ROLLBACK TRANSACTION");
        if (r->status != BQL_OK) r->failed_at = i;
    }
}

static bool failed_with(const Result *r, const char *code) { return r->status == BQL_ERROR && r->code && !strcmp(r->code, code) && !r->rows && !r->failed_at; }

// What only happened because somebody else was changing the same things at that moment.
static bool was_crossed(const SqlServer *c, const Result *r) {
    if (failed_with(r, "1205")) return true;
    // A list that waits for nobody can come across a table that is gone before it has read all of it.
    return c->quiet && (failed_with(r, "2706") || failed_with(r, "601"));
}

static void sqlserver_run(Session *s, Request *q, Result *r) {
    SqlServer *c = s->conn;
    bool fresh = false;
    // Whoever asks several things in a row may have lost it with the one before.
    if (!c || c->dead || wire_gone(&c->wire)) {
        if (c) sqlserver_close(s);
        if (s->open) { result_undone(s, r); return; }
        if (!session_open(s, r)) return;
        fresh = true;
    }
    bool was_open = s->open;
    attempt(s, q, r);
    // Two sessions can wait for each other, also when one only reads the list of tables while the other makes one. SQL Server
    // ends one of them then, and that one may ask again as long as nobody has seen a row.
    for (int again = 0; again < 3 && !was_open && q->flags & BQL_READ_ONLY && !r->flow && was_crossed(s->conn, r) && !s->cancelled; again++) {
        result_forget(r);
        attempt(s, q, r);
    }
    c = s->conn;
    if (c->quiet && !c->dead && !was_open && q->statements == 1 && !r->flow && r->status == BQL_ERROR && r->code && !strcmp(r->code, "1222") && strstr(q->list[0].sql, "/*[*/") && !s->cancelled) {
        result_forget(r);
        c->waited = true;
        attempt(s, q, r);
        c->waited = false;
        if (r->status == BQL_OK && !r->hint) r->hint = copy_text("waited");
    }
    if (!c->dead) { s->open = c->transaction != 0; return; }
    sqlserver_close(s);
    s->open = false;
    if (r->status == BQL_OK) return;
    if (was_open || q->flags & BQL_HAND) { result_undone(s, r); return; }
    // Reading again is always safe as long as nobody has seen a row. Writing is not.
    if (fresh || s->cancelled || r->status != BQL_LOST || !(q->flags & BQL_READ_ONLY) || r->columns || r->failed_at) return;
    result_forget(r);
    if (!session_open(s, r)) return;
    attempt(s, q, r);
    c = s->conn;
    if (c->dead) sqlserver_close(s);
    else s->open = c->transaction != 0;
}

const Engine sqlserver_engine = { sqlserver_open, sqlserver_run, sqlserver_close, sqlserver_cancel, sqlserver_cut,
    .loader = &sqlserver_loader, .speaks = 't', .title = "SQL Server" };
