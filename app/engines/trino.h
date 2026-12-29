// What the loader needs from the connection to Trino.
#pragma once
#include "engine.h"
#include "pack.h"

struct Loader;
extern const struct Loader trino_loader;

// Makes a value of this type out of JSON, which is written as SQL here.
void trino_from_json(Buf *out, const char *json, const char *type);

// Trino sends a row as a list. This writes the name of every field beside its value.
void trino_named(Buf *out, const char *type, const char *json, size_t n);

// The other way round, since Trino forgets a value without a word when it does not know its name. False when there is no such field.
bool trino_placed(Buf *out, const char *type, const char *json, size_t n, Buf *why);

// Runs one statement as it stands. With `last` it goes on after a stop, for what has to be cleaned up.
bool trino_say(Session *s, const char *sql, bool last, Result *r);
