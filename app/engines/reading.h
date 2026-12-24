// The small pieces that reading a statement is made of.
#pragma once
#include <stdbool.h>
#include <stddef.h>

bool letter(char c);
bool inner(char c);
const char *over_space(const char *p, char engine);
const char *over_quote(const char *p, bool slashes);
bool named(const char *p, size_t n, const char *const *list);
