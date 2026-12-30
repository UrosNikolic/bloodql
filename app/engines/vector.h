#pragma once
#include "engine.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Writes the bytes of a vector as `[1,0.5,-2.25]`, in place of what is in `out`.
void vector_text(Buf *out, const char *data, size_t n);
// Adds such a text to a statement as bytes, `x'0000803f…'`, or adds nothing and says no when it is another kind of text.
bool vector_hex(Buf *out, const char *text, size_t n);
