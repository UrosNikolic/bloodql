// Rows from a file into a table, on any database.
#pragma once
#include "read.h"

typedef struct Load Load;

// What happens to a row whose key is in the table already. It is a mistake, it stays as it is, or it takes the values of
// the file. The last one changes nothing and only counts how many there are.
enum { THERE_STOP, THERE_STAY, THERE_PUT, THERE_COUNT };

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
    // How SQL Server gets it.
    int form;
    // It is one of the columns that say which row is meant.
    bool key;
} Target;

typedef struct Loader {
    // How much goes to the server at once.
    size_t bytes;
    uint32_t rows;
    // Starts a transaction where there are any, and makes the table when it is new.
    bool (*begin)(Session *s, Load *l, Result *r);
    // Sends the rows from `l->from`, `l->many` of them, or fewer when it writes that down there. When it fails, `l->done` is how many of them are in, and
    // `l->fault` is the one among them that did not fit, or -1 when nobody knows. `l->fatal` says that no other row would fit either.
    bool (*send)(Session *s, Load *l, Result *r);
    // Keeps everything or takes it back.
    bool (*end)(Session *s, Load *l, Result *r, bool keep);
    // One statement of a script as it stands, and rows that follow a COPY of PostgreSQL. `begin` comes with the COPY itself.
    bool (*statement)(Session *s, Request *q, const Statement *st, Result *r);
    bool (*copied)(Session *s, const char *data, size_t n, bool done, bool begin, Result *r);
    // Whether every statement by itself would be a journey, and many of them in one, each ending with a zero byte.
    // `done` is how many went well before one did not.
    bool (*far)(const Session *s);
    bool (*together)(Session *s, const char *all, uint32_t count, uint32_t *done, Result *r);
    // `send` counts by itself for THERE_COUNT and adds to `l->count_of`.
    bool counts;
    // Where the server can work on rows while the next ones are read, it hears about every row as soon as it is held.
    // Rows that are in already are counted in `l->sent`. False ends everything.
    bool (*ahead)(Session *s, Load *l, Result *r);
    // For a database that takes no SQL. The letter stands for it where values are written, `know` looks up where they go
    // before anything else, and `over` forgets that again. `fit` is asked first about every value and says with `mine`
    // that it wrote it down, or why it does not fit. `put` writes the others.
    char as;
    bool (*know)(Session *s, Load *l, Result *r);
    void (*over)(Load *l);
    const char *(*fit)(Load *l, uint32_t at, const Target *t, const Cell *c, bool *mine, char *why, size_t room);
    void (*put)(Load *l, uint32_t at, int as, const char *p, size_t n);
    // Nothing can be taken back, so rows wait in a table of ours until all of them are good.
    bool waits;
    // Before the first statement of a script, where a file has to be held open for all of them.
    bool (*open)(Session *s, Result *r);
} Loader;

// How a value goes to `put`.
enum { LOAD_NULL, LOAD_TEXT, LOAD_BYTES, LOAD_NUMBER, LOAD_LIST };

typedef struct { uint64_t line; uint32_t order; const char *column; char *value, *problem, *key; } Bad;

struct Load {
    const Loader *way;
    // For THERE_COUNT, how many rows and different keys the file has, and how many of the keys are in the table.
    struct { uint64_t rows, keys, there; } count_of;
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
    // Set by `know` when the values decide what a column becomes, so all of them are looked at first.
    bool ahead;
    // What is held now is the end of the file.
    bool last;
    // For a loader whose rows wait, the name of that table once it is there, and whether they go in directly all the same.
    char *waiting;
    bool direct;
    // One of the four above, and how many rows were not in the table before.
    int there;
    uint64_t fresh;
    // Rows the way the server takes them, one after another.
    Buf rows;
    size_t *starts;
    uint64_t *lines;
    uint8_t *gone;
    // Which value of a row somebody finds it by, or -1, and that value of every row that is held.
    int64_t tells;
    Buf keys;
    size_t *key_at;
    uint32_t held, room;
    uint32_t from, many, done, window, sent;
    // So many of the next rows are known to hold one that does not fit, and so many went in since the last such row.
    uint32_t suspect, since;
    // So many before it are thought to be good and go first, and the one after them goes alone when it is only a guess.
    uint32_t sure;
    bool alone;
    // Which of the rows that were sent it may have been by the words of the server, or -1.
    int64_t guess;
    int64_t fault;
    // The value that did not fit, for as long as `send` needs to be asked again, or null.
    const char *fault_value;
    // Counts how often the rows that are held were replaced by others.
    uint64_t batch;
    bool fatal, made, refused;
    // A row was refused because its key is there already.
    bool clash;
    // A long text came where a new table of SQL Server has a short column, see `widens`.
    bool narrow;
    // The largest single row the server takes, or zero.
    size_t largest;
    Bad *bad;
    uint64_t bads, bad_room, bad_rows, in;
    Buf space, other;
    void *own;
};

extern const Loader pg_loader, mysql_loader, sqlite_loader, clickhouse_loader, sqlserver_loader, convex_loader, duck_loader;
bool sqlserver_statement(Session *s, Request *q, const Statement *st, Result *r);
// Rows for the INSERT BULK before them, one value of such a row, and the form it takes.
bool sqlserver_rows(Session *s, const void *data, size_t len, bool last, Result *r);
void sqlserver_put(Load *l, uint32_t at, bool null, const char *p, size_t n);
int sqlserver_form(const Target *t);
bool sqlserver_managed_sql(const char *sql);
bool sqlserver_fits(const Target *t, const char *p, size_t n);

// Whether these bytes are text in UTF-8.
bool good_letters(const uint8_t *p, size_t n);

// The file that a request tells about, with how it is written.
Source *source_from(const Statement *st);
void load_run(Session *s, Request *q, Result *r);
// Writes a value down as it stands.
void load_put(Load *l, uint32_t at, int as, const char *p, size_t n);
// `insert into t (a, b)` or what else begins with these words.
void load_names(const Load *l, Buf *out, const char *begin);
// The columns one after another, each written like `pattern` with its name instead of `@` and its number,
// counted from one, instead of `#`.
enum { EVERY, KEYS, OTHERS };
uint32_t load_each(const Load *l, Buf *out, int which, const char *between, const char *pattern);
// Where rows wait before they meet the table, and the statement that makes it.
void load_waiting(const Load *l, Buf *out);
void load_make_waiting(const Load *l, Buf *out);
