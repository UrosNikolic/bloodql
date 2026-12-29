// A database behind the web API of a company, such as Cloudflare D1 and Convex. Every request is a journey of its own over
// one connection that stays open.
#pragma once
#include "web.h"

#include <openssl/evp.h>

typedef struct {
    // How a person knows the database, who runs it, and the word that stands before the key, or null when the headers say it.
    const char *title, *owner, *scheme;
    // How much of an answer is read, in megabytes, and what to do when it is more.
    uint32_t most;
    const char *smaller;
} About;

typedef struct {
    const About *about;
    Web web;
    Address address;
    // What runs now has to happen, also when the person stopped everything else.
    bool forcing;
    // What is on its way is waited for, also when the person stops, since what comes after has to know whether it happened.
    bool held;
    // What stands behind the key when somebody else is meant to ask, or null.
    const char *acting;
    // How many seconds an answer may take when it is known that it may never come, or zero for as long as it needs.
    int brief;
    // Where a good answer goes instead of the memory, with a sum over it and how many bytes there were. Null for most.
    FILE *into;
    EVP_MD_CTX *sum;
    uint64_t poured;
} Service;

// Fills the answer and returns false.
bool service_fail(Result *r, uint32_t status, const char *code, const char *why);
// The same with the name of the database in place of every `@`, and of who runs it in place of every `^`.
bool service_say(const Service *v, Result *r, uint32_t status, const char *code, const char *why);
bool service_stopped(Session *s);
// Reads host and port of the session, with this host when it names none. False when they are no address.
bool service_address(Session *s, Address *a, const char *host);
// Why a key cannot stand in a request at all, or true.
bool service_key(const Session *s, const Service *v, const char *what, Result *r);
void service_disconnect(Session *s, Service *v);
// From here on, or no longer, what is sent is waited for. A stop then counts before the next one.
void service_hold(Session *s, Service *v, bool on);
// Connects when nothing is connected.
bool service_reach(Session *s, Service *v, bool force, Result *r);
// Sends a body to the address, or asks for it without one, and reads the whole answer. True when one came, whatever it
// says, which `web.code` tells.
bool service_ask(Session *s, Service *v, const char *more, const char *body, bool read, bool force, Buf *reply, Result *r);
// Called from another thread, to stop it and to end a line that says nothing any more.
void service_cancel(Service *v);
void service_cut(Service *v);
