// One session is one background thread that owns one database connection, so the window never
// waits for a network or a disk. Blood sends requests and is woken through a pipe when a
// result is ready.
#pragma once
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { BQL_READ_ONLY = 1u, BQL_ALL_OR_NOTHING = 2u, BQL_REBUILD = 4u, BQL_EACH = 8u, BQL_HAND = 16u,
       // Runs in a transaction that is always taken back.
       BQL_TRIAL = 32u,
       // The app wrote these statements itself, to see what there is. They read no rows of a person.
       BQL_OURS = 64u,
       // The app asks for statements of other people, whose texts are left out when personal data is hidden.
       BQL_LOOKS = 128u,
       // Runs the statements and then tells of every notification until somebody stops it. Only for PostgreSQL.
       BQL_HEAR = 256u };
enum { BQL_OK = 0u, BQL_ERROR = 1u, BQL_CANCELLED = 2u, BQL_LOST = 3u };

typedef struct {
    char *data;
    size_t len, cap;
} Buf;

// Rows are kept as one block. Each value is its length and then its text, going along each row.
typedef struct Result {
    struct Result *next;
    uint64_t session, ticket;
    // The window that asked. Everything outside a window belongs to number zero.
    uint32_t window;
    uint32_t status, columns;
    uint64_t rows, affected, micros;
    bool truncated;
    // A transaction is still open on the session after this.
    bool open;
    // The answers of later statements follow, with the same ticket.
    bool more;
    // How many answers of the same request came before this one. A statement can have several.
    uint32_t part;
    // Which statement of a batch failed, counted from zero.
    uint32_t failed_at;
    // How far into the statement the error is, counted in characters from one. Zero when unknown.
    uint32_t position;
    char *error, *code, *hint, *command;
    // `places` holds the schema, table and column a value comes from, one on each line, where the server names them.
    char **names, **types, **places;
    uint32_t *type_ids, *table_ids, *table_columns;
    Buf text;
    // Where every 32nd value starts, so any value is at most 31 short steps away.
    uint64_t *marks;
    size_t marks_cap;
    // How many values of the unfinished last row are in.
    uint32_t filled;
    // Where each row stood before the rows were sorted, or null.
    uint32_t *order;
    // The answer that a comparison was made from, which it owns.
    struct Result *source;
    // Where the values go instead of into `text`, and whether the next one is written in SQL as it is.
    struct Flow *flow;
    bool raw;
    // The rows are documents of Convex, where a field may hold anything. Their values are written so that each says what it is,
    // such as 5n, "5" and [1], and the next one may be a field that is not there.
    bool documents, lacks;
    // What the columns are really called, where SQL needs another name to tell `Name` from `name`. Null for all others.
    char **called;
    // Texts in quotes are left out of every value. With 2 those in double quotes are texts as well.
    uint8_t blurs;
    // How many bytes a file got.
    uint64_t written;
    // How many documents of Convex came for this answer, and whether Convex had to look through a table without an index.
    uint64_t looked;
    bool sifted;
    // Personal data is taken out, with these names of a person's own, and which columns are hidden as a whole.
    const char *hides;
    uint8_t *veiled;
} Result;

typedef struct {
    const char *sql;
    uint32_t params;
    const char **values;
    // How long each of them is, since a text can have a zero byte inside.
    uint32_t *sizes;
    // How many rows this statement must change, or -1 when it does not matter.
    int64_t expected;
} Statement;

typedef struct Request {
    struct Request *next;
    uint64_t ticket;
    uint32_t window;
    uint32_t flags, statements;
    uint64_t max_rows;
    Statement *list;
    char *block;
    // The file that the rows go to, or null.
    struct Flow *flow;
    // The rows of a file go into a table. The statements say which, as `load.c` reads them.
    bool load;
    // A backup is made or brought back. The one statement says how, as `backup.c` reads it.
    bool backup;
    // The names that stay hidden, or null when nothing does. See `hiding.h`.
    char *hides;
    // Statements that only say whom something belongs to and who may use it are left out of a script.
    bool bare;
} Request;

typedef struct Session Session;

typedef struct {
    // Both return false and fill `r` with the reason when they fail.
    bool (*open)(Session *s, Result *r);
    void (*run)(Session *s, Request *q, Result *r);
    void (*close)(Session *s);
    // Called from another thread while `run` is busy.
    void (*cancel)(Session *s);
    // Ends a connection that says nothing any more, so that `run` stops waiting for it. Called from another thread, with
    // the lock of the session held.
    void (*cut)(Session *s);
    // Work that was asked for is done even when the session is closed right after, such as saving a password.
    bool finishes;
    // How rows of a file get in, or null.
    const struct Loader *loader;
    // Which SQL it takes: 'p' for PostgreSQL, 's' for SQLite, 'm' for MySQL, 'c' for ClickHouse, 't' for SQL Server, 'r' for Trino and 'd' for DuckDB. What it is called.
    char speaks;
    const char *title;
    // What it was sent stays, because no transaction can be kept open for more than one journey.
    bool lasting;
    // It can run changes and take them back, or hold them back, so that a trial changes nothing.
    bool tries;
} Engine;

struct Session {
    uint64_t id;
    // The window whose work this is, which can change while it runs.
    _Atomic uint32_t window;
    const Engine *engine;
    char *target, *password;
    // Where the password is kept, for when none was given.
    char *secret;
    // Personal data stays hidden, with these names of a person's own, or null.
    char *hides;
    bool always;
    // An agent or the assistant reads here, so what may be a key stays away from it.
    bool agent;
    // The SSH server and key file to go through, or empty.
    char *ssh, *ssh_key;
    // The SSH servers on the way to that one, with commas between, and the socket of the agent that has the keys, or null.
    char *ssh_jump, *ssh_agent;
    // The other ways there, which are a proxy and a program that makes a tunnel on the port it is told, or null.
    char *proxy, *proxy_command;
    // The name that the certificate of the server has to show when it is not the host, or null.
    char *server_name;
    // Where the server sent this session on to while it signed in, or null.
    char *moved_host, *moved_port;
    // What a person typed for the proxy and for the client key. Null means the keyring is asked.
    char *proxy_password, *key_password;
    // How the server showed itself. See `papers.c`.
    char *papers;
    // A command that prints the password, or null, and what runs in every session before anything else, or null.
    char *asks;
    struct Request *start;
    bool starting;
    // How long reading may take, and after how many seconds without work the connection is closed. Zero is no limit.
    uint64_t most;
    uint32_t rest;
    // When the running statement has had its time, and whether that is why it was stopped.
    uint64_t until;
    bool overdue;
    void *conn;
    void *extra;
    pthread_mutex_t lock;
    pthread_cond_t wake;
    Request *first, *last;
    bool closing, busy, cancelled;
    // A transaction was left open by the last request. Only its own thread uses this.
    bool open;
    // Threads that are cancelling this session's work, which must finish before it is freed.
    uint32_t cancelling;
    uint64_t running;
    // When the statement that runs now began.
    uint64_t began;
    // When it last had something to do, in seconds that go on while the computer sleeps, and how often it was opened.
    int64_t used;
    uint32_t turn;
    // How far writing a file has come, for the window to look at.
    _Atomic uint64_t seen_rows, seen_bytes;
    // Its number on the server, by which others there know it.
    _Atomic uint32_t number;
    // How far the last change came, which is all that is known when the connection breaks. 0 is that nothing was sent, 1 that
    // it began, and 2 that the server was asked to keep it. Then the number of its transaction, when there is one.
    _Atomic uint32_t stage;
    _Atomic uint64_t xid;
    // How many rows the running statement has to go through, as far as the server knows.
    _Atomic uint64_t seen_all;
    // Somebody reads what the server says beside its answers, and what it said since they last looked. Each one is a letter
    // for how bad it is, the text and a 0x1e. `unsaid` counts those that there was no room for.
    bool listens, quiet;
    Buf said;
    uint64_t unsaid;
};

extern const Engine pg_engine, sqlite_engine, d1_engine, keyring_engine, convex_engine, mysql_engine, clickhouse_engine, sqlserver_engine, timer_engine, hook_engine, mail_engine, door_engine, mind_engine, renew_engine, trino_engine, duck_engine, pick_engine;

// Returns a copy the caller frees, or null.
char *keyring_read(const char *id);

// Something a server said beside its answer. `level` is i for a remark, w for a warning and d for a detail.
void session_note(Session *s, char level, const char *text);
// The same for words of our own, which hold nothing personal and may not get lost.
void session_signal(Session *s, char level, const char *text);
// The number of the window that is at work.
uint32_t window_at_work(void);
/* Asks the window to look again, from any thread. */
void session_wake(void);
#ifdef __APPLE__
// The path of an NSURL, for whoever frees it. `new` is a file that is not there yet. In `links.c`.
char *mac_path(void *file, bool new);
#endif
void result_fail(Result *r, uint32_t status, const char *message);
// Says what a column is really called, when SQL has another name for it.
void result_called(Result *r, uint32_t column, const char *name);
void result_columns(Result *r, uint32_t n);
void result_value(Result *r, const char *data, size_t len, bool null);
// A null for a value that is not there at all, which some databases tell from a null.
void result_absent(Result *r);
/// Two signs for every byte, without an end. Pictures have millions of them.
void hex_of(char *to, const void *from, size_t n);
// The first value of an answer as a whole number. Values have no end mark, only a length.
bool result_number(const Result *r, uint64_t *out);
// One value of an answer that is still in memory, or null. It does not end with a zero byte.
const char *result_cell(const Result *r, uint64_t row, uint32_t column, size_t *len);
char *copy_text(const char *s);
char *copy_bytes(const uint8_t *p, size_t len);
// Hands over the answer of statement `i` when each one was asked for and more follow. `r` is empty after that.
void result_forget(Result *r);
void result_step(Session *s, Request *q, Result *r, uint32_t i);
// Hands over what there is so far, always, and `r` is empty after that.
void result_piece(Session *s, Request *q, Result *r, uint32_t i);
// The same for a statement that goes on with another set of rows. A loop can give endlessly many, so that stops at some point.
void result_more(Session *s, Request *q, Result *r, uint32_t i);

// Why a statement may not run where only reading is allowed, or NULL. In `reading.c`.
const char *reaches_out(const char *sql, char engine, bool slashes, bool in_double, bool agent);
// The same for the settings of SQLite. A person may set what ends with the session, and an agent nothing.
const char *pragma_refuses(const char *sql, bool agent);
// Whether a statement opens, ends or marks a transaction itself. In `reading.c`.
bool controls(const char *sql, char engine);
// The answer when a connection went away with a transaction that was not committed.
void result_undone(Session *s, Result *r);

// How many values share one mark.
enum { STEP = 32 };

// Frees an answer with everything in it.
void result_drop(Result *r);
Result *result_new(void);
