// The fonts of this computer.
#pragma once
#include <stdbool.h>

// Writes the name of every font that has our letters to a file, one on a line, after a 1 when its letters are
// equally wide. Gives how many.
int fonts_write(const char *out);
bool font_has_letters(const char *path, int index, const char *name);
bool font_is_even(const char *path, int index, const char *name);
// Writes a copy whose letters are as wide and as high as those of `like`. Gives what is wrong, or nothing.
const char *font_fit(const char *path, int index, const char *name, const char *like, const char *out);
// Writes such copies of two fonts, for text and for code, into a folder. An empty name is left out. `like` is the
// folder with the fonts of the app.
const char *fonts_make(const char *text, const char *code, const char *like, const char *out);
