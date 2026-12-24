// Rows from a file into a table, on any of the four databases.
#pragma once
#include "read.h"

typedef struct Load Load;

typedef struct Loader {
    // How much goes to the server at once.
    size_t bytes;
    uint32_t rows;
    // Starts a transaction where there are any, and makes the table when it is new.
    bool (*begin)(Session *s, Load *l, Result *r);
    // Sends the rows from `l->from`, `l->many` of them. When it fails, `l->done` is how many of them are in, and
    // `l->fault` is the one among them that did not fit, or -1 when nobody knows. `l->fatal` says that no other row would fit either.
    bool (*send)(Session *s, Load *l, Result *r);
    // Keeps everything or takes it back.
    bool (*end)(Session *s, Load *l, Result *r, bool keep);
    // One statement of a script as it stands, and rows that follow a COPY of PostgreSQL. `begin` comes with the COPY itself.
    bool (*statement)(Session *s, Request *q, const Statement *st, Result *r);
    bool (*copied)(Session *s, const char *data, size_t n, bool done, bool begin, Result *r);
} Loader;

typedef struct {
    // Which value of the file goes here, or UINT32_MAX for none.
    uint32_t from;
    // The name as SQL writes it, and as a person reads it.
    const char *name, *plain, *type;
    int kind, order;
    bool required;
    // How many letters or bytes fit, or zero for any number.
    uint64_t length;
    bool in_bytes;
    // For whole numbers, how many bits, and whether there are ones below zero. For others, the digits.
    int bits, digits, scale;
    bool below;
} Target;

typedef struct { uint64_t line; uint32_t order; const char *column; char *value, *problem; } Bad;

struct Load {
    const Loader *way;
    char engine;
    Session *s;
    Request *q;
    Result *r;
    const char *before, *undo, *table;
    Target *targets;
    uint32_t count;
    Source *src;
    // Rows that do not fit are left out, instead of ending everything.
    bool skip;
    // Nothing is sent. Every value is only tried.
    bool trying;
    // Rows the way the server takes them, one after another.
    Buf rows;
    size_t *starts;
    uint64_t *lines;
    uint8_t *gone;
    uint32_t held, room;
    uint32_t from, many, done, window;
    int64_t fault;
    bool fatal, made, refused;
    // The largest single row the server takes, or zero.
    size_t largest;
    Bad *bad;
    uint64_t bads, bad_room, bad_rows, in;
    Buf space, other;
    void *own;
};

extern const Loader pg_loader, mysql_loader, sqlite_loader, clickhouse_loader;

// The file that a request tells about, with how it is written.
Source *source_from(const Statement *st);
void load_run(Session *s, Request *q, Result *r);
// `insert into t (a, b)` or what else begins with these words.
void load_names(const Load *l, Buf *out, const char *begin);
