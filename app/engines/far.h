// SQLite for the engine, either in this program or on another computer. There, `helper.py` hands each call to the SQLite of
// that computer over ssh. The names are those of SQLite with `lite` in front, and they do the same.
#pragma once
#include "engine.h"

#define SQLITE_ENABLE_COLUMN_METADATA 1
#include <sqlite3.h>

typedef struct Seat Seat;

typedef struct {
    // One of the two.
    sqlite3 *here;
    Seat *there;
    // Another file is at the path now, or none.
    bool moved;
    // What a column holds, for an engine that has the rows elsewhere and knows better. It gives null where it does not.
    const char *(*type)(void *who, const char *table, const char *column);
    // What it is really called, where SQL needs another name for it.
    const char *(*called)(void *who, const char *table, const char *column);
    void *who;
} Lite;

typedef struct { int kind; int64_t whole; double real; const char *text; uint32_t len; } LiteCell;

typedef struct {
    Lite *db;
    sqlite3_stmt *here;
    // The rest is for a statement on another computer.
    uint32_t number, params, columns;
    char **names;
    bool reads, bound;
    LiteCell *binds, *row;
    // Rows that came along with the ones asked for, and what follows them.
    Buf ahead;
    size_t at;
    uint32_t left;
    int then;
    char said[48];
    uint32_t said_len;
} LiteStmt;

// How SQLite says that a null stands for a value that is not there at all. Only engines of ours do that.
// And that a text would be read as something else without quotes around it, such as "5" beside the number 5.
// `LITE_BIG` is an int64 beside other numbers, which JavaScript writes as 5n. `LITE_JSON` is what SQLite itself puts on the answer of its json().
// `LITE_YES` is a 1 or a 0 that stands for true or false.
enum { LITE_ABSENT = 77, LITE_QUOTED = 78, LITE_BIG = 79, LITE_YES = 80, LITE_JSON = 74 };
// Runs one statement and puts its rows into `r`.
bool lite_one(Lite *db, Request *q, const Statement *st, Result *r);

// Opens the file of the session. Fills `r` when it cannot.
Lite *lite_open(Session *s, Result *r);
void lite_close(Lite *db);
// Called from another thread. Never waits.
void lite_stop(Lite *db);
// Ends the line of a file on another computer, for everybody who uses it.
void lite_cut(Lite *db);
// Whether the line to the other computer broke, so nothing more comes from there.
bool lite_lost(const Lite *db);

int lite_exec(Lite *db, const char *sql);
// The same where nobody asks how it went, so nobody waits for the answer either.
void lite_tell(Lite *db, const char *sql);
void lite_attach_limit(Lite *db, int most);
bool lite_autocommit(const Lite *db);
int64_t lite_changes(const Lite *db);
const char *lite_errmsg(const Lite *db);
// What SQLite calls by its own names, in words that say what is wrong with the file. Everything else stays as it is.
const char *lite_plain(const Lite *db);
int lite_errcode(const Lite *db);
int lite_extended(const Lite *db);
int lite_offset(const Lite *db);

// `*out` is null for a text without a statement in it.
int lite_prepare(Lite *db, const char *sql, LiteStmt **out, const char **rest);
void lite_finalize(LiteStmt *st);
void lite_reset(LiteStmt *st);
// `ahead` is how many rows may be fetched at once, for when somebody waits far away.
int lite_step(LiteStmt *st, uint32_t ahead);
bool lite_reads(const LiteStmt *st);
int lite_columns(const LiteStmt *st);
const char *lite_param(const LiteStmt *st, int i);
enum { LITE_NAME, LITE_TYPE, LITE_TABLE, LITE_ORIGIN };
const char *lite_about(const LiteStmt *st, int i, int what);

// What is bound has to stay where it is until the next step.
void lite_bind_null(LiteStmt *st, int at);
void lite_bind_whole(LiteStmt *st, int at, int64_t v);
void lite_bind_real(LiteStmt *st, int at, double v);
void lite_bind_text(LiteStmt *st, int at, const char *p, uint64_t n);
void lite_bind_blob(LiteStmt *st, int at, const char *p, uint64_t n);

LiteCell lite_far_cell(LiteStmt *st, int i);
static inline int lite_kind(LiteStmt *st, int i) { return st->here ? sqlite3_column_type(st->here, i) : st->row[i].kind; }
static inline double lite_real(LiteStmt *st, int i) { return st->here ? sqlite3_column_double(st->here, i) : st->row[i].real; }
static inline int64_t lite_whole(LiteStmt *st, int i) { return st->here ? sqlite3_column_int64(st->here, i) : lite_far_cell(st, i).whole; }
// Text, or the bytes of a blob. A number comes as SQLite writes it.
static inline const char *lite_text(LiteStmt *st, int i, size_t *n) {
    if (st->here) {
        const char *p = sqlite3_column_type(st->here, i) == SQLITE_BLOB ? sqlite3_column_blob(st->here, i) : (const char *)sqlite3_column_text(st->here, i);
        *n = (size_t)sqlite3_column_bytes(st->here, i);
        return p;
    }
    LiteCell c = lite_far_cell(st, i);
    *n = c.len;
    return c.text;
}

// ---- only for a file on another computer

// Many rows at once. The cells go along each row, `wide` of them, and `keys` says which ones find a row that is there.
// Gives how many went in before one was refused, which is all of them when that is `rows`.
uint32_t lite_many(Lite *db, LiteStmt *put, LiteStmt *known, LiteStmt *change, const LiteCell *cells, const bool *keys, uint32_t wide, uint32_t rows, uint64_t *fresh);
// Many statements at once, each ending with a zero byte. Gives how many went well before one did not.
uint32_t lite_together(Lite *db, const char *all, uint32_t count);
// A copy of the whole database comes into the file `fd`, or that file goes into the database.
bool lite_fetch(Session *s, Lite *db, int fd, Result *r);
bool lite_send(Session *s, Lite *db, int fd, Result *r);
// Keeps a copy beside the file on that computer, and gives its path.
char *lite_keep(Session *s, Lite *db, const char *path, Result *r);
// Makes an empty file there, or takes one away that this made.
bool lite_make(Session *s, const char *path, Result *r);
void lite_unmake(Session *s, const char *path);
