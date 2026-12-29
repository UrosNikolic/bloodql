// Personal data that stays hidden. Values are taken out where answers come in, so they never reach the window, the
// clipboard, a file or an agent. A statement that could tell something about them in another way is not sent.
#pragma once
#include <stdbool.h>
#include <stddef.h>

// What stands in the place of a hidden value. It is always the same, so not even the length is told.
#define HIDDEN "\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2\xe2\x80\xa2"

// `own` holds the names that a person added or took out, one on each line, as +name or -name. A star stands for anything.
bool hidden_name(const char *own, const char *name, size_t n);
// Whether a value is an email address, a phone number, a card, a bank account or a social security number.
bool personal_value(const char *p, size_t n, bool text);
// A key of a JSON value, or a field that the type of a column names.
bool hidden_inside(const char *own, const char *p, size_t n);
bool hidden_field(const char *own, const char *type);
// Why a statement could give away what is hidden, or NULL. `engine` is p, m, s or c.
const char *gives_away(const char *own, const char *sql, char engine);
