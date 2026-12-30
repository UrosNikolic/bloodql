#pragma once
#include "engine.h"

// Every version of MariaDB is larger than every one of MySQL this way. 10.11.6 is 10101106.
#define MARIA 10000000

// The number of a version such as `9.4.0`, `5.5.5-10.11.6-MariaDB` or `11.4.2-MariaDB-log`.
int mysql_number(const char *version, bool maria);

// The version itself, without the old one of MySQL that MariaDB puts before its own up to 10.11.
const char *mysql_said(const char *version);

// The answer of the sign-in called ed25519. 64 bytes that prove the password without telling it.
bool maria_ed25519(const char *password, const uint8_t challenge[32], uint8_t out[64]);

// The answer of the sign-in called parsec, 32 bytes of ours and 64 that prove the password. `salt` is what the server sent.
bool maria_parsec(const char *password, const uint8_t challenge[32], const uint8_t *salt, size_t n, uint8_t out[96]);

// What MariaDB calls the type of a column, from the extra words behind its name, or null when they say nothing new.
const char *maria_type(const uint8_t *extra, size_t n);
