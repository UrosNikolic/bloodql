// A plain or encrypted connection to a server, for the engines that speak their own protocol.
#pragma once
#include "engine.h"
#include "tunnel.h"

#include <openssl/ssl.h>

typedef struct {
    int fd;
    SSL *ssl;
    SSL_CTX *ctx;
    Tunnel *tunnel;
    // Bytes that have arrived and are not used yet.
    char *data;
    size_t from, to;
} Wire;

// The value of one setting in a connection text, or `otherwise`. The caller frees it.
char *wire_setting(const char *target, const char *name, const char *otherwise);
// The host and port to go to, without the name of an instance behind the host, which is where the server sent this session on to if it did. The caller frees them.
char *wire_host(const Session *s);
char *wire_port(const Session *s, const char *otherwise);
// Validates a connection text and returns its optional SQL Server certificate pin.
bool wire_server_pin(const char *target, char **pin);
bool wire_wants_tls(const char *target);

// Connects, through SSH when the session says so. On failure `r` says why and nothing is left open.
bool wire_open(Wire *w, Session *s, const char *port, Result *r);
// Like the one above, but through the tunnel another connection already has.
bool wire_open_beside(Wire *w, Session *s, const char *port, const Tunnel *tunnel, Result *r);
bool wire_encrypt(Wire *w, Session *s, Result *r);
// The BIO belongs to this call. TDS 7.x wraps the handshake in its own packets.
bool wire_encrypt_tds(Wire *w, Session *s, Result *r, BIO *transport, const char *pin);
// TDS 8 is encrypted from the first byte, and says so in the handshake.
bool wire_encrypt_strict(Wire *w, Session *s, Result *r, const char *pin);
// Until this is called, a silent server is given up on after ten seconds.
void wire_be_patient(Wire *w);
// Gives up on a silent server after so many seconds.
void wire_patience(Wire *w, int seconds);
// Ends whatever another thread waits for on this connection.
void wire_stop(Wire *w);
void wire_close(Wire *w);
// Whether the server has hung up while nothing was asked of it.
bool wire_gone(Wire *w);

bool wire_send(Wire *w, const void *data, size_t len);
// Reads what has arrived, at least one byte. Returns 0 when the connection is over.
size_t wire_some(Wire *w, void *out, size_t room);
bool wire_exactly(Wire *w, void *out, size_t len);
// Whether the line just ended because the other side wants a client certificate, or another one. Asked right after reading failed.
bool wire_papers_refused(const Wire *w, bool *sent);
