#pragma once
#include "engine.h"

// The oldest server whose tables and other things can be listed.
#define PG_OLDEST 90400

// A question of the app in the words of a server of this version, or null when it is the same for all of them.
char *words_for(const char *sql, int version);

// Before version 12 a server writes decimals so exactly that 0.1 becomes 0.100000000000000006. This makes it 0.1 again, in
// place, with as many digits as the very same number needs and no more. It also takes a list or a shape of them.
void shorten(char *text, bool single);

// Whether values of this type are such decimals. 1 for float4, 2 for float8 and shapes, 0 for everything else.
int decimals(unsigned type);
