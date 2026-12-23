#pragma once
#include "engine.h"

typedef struct Tunnel Tunnel;

Tunnel *tunnel_open(const char *ssh, const char *key, const char *host, const char *port, Result *r);
int tunnel_port(const Tunnel *t);
void tunnel_close(Tunnel *t);
