#pragma once
#include "engine.h"

typedef struct Tunnel Tunnel;

// The way through SSH that `s` asks for. ssh may want to know something from the person first.
Tunnel *tunnel_open(Session *s, const char *host, const char *port, Result *r);
int tunnel_port(const Tunnel *t);
void tunnel_close(Tunnel *t);
