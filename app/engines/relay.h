#pragma once
#include "engine.h"

typedef struct Relay Relay;

// Whether this is the address of a proxy, such as socks5://ana@proxy.example.com:1080 or http://proxy:3128.
bool relay_is_proxy(const char *way);
// Listens on a port of this computer that leads through the proxy to `host`. Null says in `why` what is wrong, which is
// known at once because the whole way is tried first.
Relay *relay_open(const char *way, const char *password, const char *host, const char *port, int *local, char *why, size_t room);
void relay_close(Relay *r);
