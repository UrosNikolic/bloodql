#pragma once
#include "engine.h"

typedef struct Tunnel Tunnel;

// Whether the server is reached through something else, which is SSH, a proxy or a program that makes a tunnel.
bool tunnel_wanted(const Session *s);
// The way there that `s` asks for. ssh may want to know something from the person first.
Tunnel *tunnel_open(Session *s, const char *host, const char *port, Result *r);
int tunnel_port(const Tunnel *t);
void tunnel_close(Tunnel *t);

// Whether the session is stopped or closed while it waits.
bool ssh_leaving(Session *s);
// Takes `user@host:port` apart. False when ssh could take it for something else.
bool ssh_place(const char *ssh, char *where, size_t room, char *port, size_t port_room);
// What ssh said, as something a person can use.
void ssh_explain(char *out, size_t cap, const char *said, const struct Asking *a);
