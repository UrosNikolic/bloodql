// Asks a web server for something, for webhooks and for the assistant.
#pragma once
#include "wire.h"

#include <stdio.h>

typedef struct {
    bool tls;
    // Whether the address named the port itself.
    bool own_port;
    char host[256], port[8];
    // The rest of the address, without what follows a `#`. It points into the text that was read.
    const char *path;
    size_t path_len;
} Address;

typedef struct {
    Wire wire;
    int code;
    // Reuse the connection only when the caller asked and the response ended cleanly.
    bool keep, broken;
    // What is left of this piece of the answer, and of the whole answer when its length is known.
    bool pieces, sized, over;
    uint64_t left;
    // The answer comes as events, one after another.
    bool events;
    // How many seconds the server asks to wait, or zero.
    uint32_t wait;
    // Another method than the usual one, with a space behind it, or null.
    const char *method;
    // A file that is the body instead of the text, how long it is, and what it holds. Null for everything else.
    FILE *from;
    uint64_t size;
    const char *type;
    // Hears how much of that file is sent.
    _Atomic uint64_t *sent;
    // Hears every header of an answer, with this in front, or null.
    void (*heard)(void *hears, const char *name, const char *value);
    void *hears;
} Web;

void web_push(Buf *b, const char *data, size_t len);
void web_say(Buf *b, const char *text);

// Whether this name means this computer.
bool web_here(const char *host);
// Whether it is an address inside a home or an office.
bool web_near(const char *host);
// Letters, digits, dots and dashes, so a host can never add anything to a setting or a header.
bool web_plain(const char *host);
// False when the address cannot be read.
bool web_address(const char *url, Address *a);

// Connects to a host. Its certificate has to be good.
bool web_reach(Wire *w, Session *s, const char *host, const char *port, bool tls, Result *r);
// Reads one line without its end. False when the server hung up or the line is absurdly long.
bool web_line(Wire *w, char *out, size_t room);

// Sends a request over a connection that is open and reads the answer up to its body. `more` holds further headers,
// each with its line end. Without a body it is a GET. False when no answer came.
bool web_ask(Web *web, const Address *a, const char *more, const char *body);
// Reads what has arrived of the body, at least one byte. Zero when it is over.
size_t web_some(Web *web, char *out, size_t room);
// Whether the next read would wait for the server.
bool web_idle(const Web *web);
