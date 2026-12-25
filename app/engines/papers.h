// Certificates and the keys that belong to them.
#pragma once
#include "engine.h"
#include <openssl/ssl.h>

// Whether the key in this file can be used with `password`, which may be null. Says in `why` what is wrong otherwise.
bool key_opens(const char *path, const char *password, char *why, size_t room);
// Whether the certificate files that this connection names are there. Fails `r` with the one that is not.
bool papers_there(Session *s, Result *r);
// Keeps with the session how the server showed itself, for `bql_papers`.
void papers_keep(Session *s, SSL *ssl);
