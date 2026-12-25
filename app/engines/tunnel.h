#pragma once
#include "engine.h"

typedef struct Tunnel Tunnel;

// Whether the server is reached through something else, which is SSH, a proxy or a program that makes a tunnel.
bool tunnel_wanted(const Session *s);
// The way there that `s` asks for. ssh may want to know something from the person first.
Tunnel *tunnel_open(Session *s, const char *host, const char *port, Result *r);
int tunnel_port(const Tunnel *t);
void tunnel_close(Tunnel *t);
