// The small pieces that reading a statement is made of.
#pragma once
#include <stdbool.h>
#include <stddef.h>

bool letter(char c);
bool inner(char c);
const char *over_space(const char *p, char engine);
const char *over_quote(const char *p, bool slashes);
const char *over_brackets(const char *p);
bool two_ways(const char *sql);
bool named(const char *p, size_t n, const char *const *list);

// One piece of T-SQL. `kind` is w for a word, n for a name in brackets or double quotes, s for a text, 0 for a number,
// $ for a sign of money and ? for a number that could be read in two ways. Anything else is the sign itself.
// Names and texts come without what stands around them.
typedef struct { const char *from; size_t len; char kind; } Piece;

// Takes the next piece and moves on. False at the end.
bool tsql_next(const char **at, Piece *out);
bool piece_is(const Piece *one, const char *word);
bool piece_in(const Piece *one, const char *const *list);
bool starts_tsql(const char *p, size_t n);
bool begins_work(const Piece *behind);
size_t tsql_plain(const char *name, size_t n, char *out, size_t room);
const char *tsql_refuses(const char *sql, bool planned, bool ours);
