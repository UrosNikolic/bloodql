// A file of SQL, one statement after another, as large as it may be.
#pragma once
#include "load.h"

typedef struct Script Script;
struct Script {
    char engine;
    // Gets each statement, which ends with a zero byte. False ends the reading.
    bool (*statement)(Script *c, char *sql, size_t n, uint64_t line);
    // Gets what stands behind a COPY of PostgreSQL. `done` comes with its last piece.
    bool (*data)(Script *c, const char *data, size_t n, bool done);
    void *arg;
    Source *src;
    // Set while a COPY takes its rows.
    bool copying;
    // Where the reading is.
    char ends[16], tag[64], word[24];
    size_t at, begin, letters;
    uint64_t line, first;
    int mode, deep, parens, blocks, words;
    bool slash, solid, begun, trigger, routine, ended;
};

size_t script_take(Script *c, char *data, size_t n, bool last);
// Runs a file of SQL. The one statement says which, and whether what fails is left out.
void script_run(Session *s, Request *q, Result *r);
// What a file holds and how it is written, for the one statement that says which.
Result *look_at(const Statement *st);
bool is_word(const char *p, const char *word);
