// The ids of Convex, which carry the number of their table and a sum of their bytes.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The number of the table that an id belongs to, or zero when it is no id at all.
uint32_t convex_id_number(const char *id, size_t n);
// Whether this is an id that Convex made. Nothing else has the right sum at its end, but for one in 65,536.
bool convex_is_id(const char *id, size_t n);
