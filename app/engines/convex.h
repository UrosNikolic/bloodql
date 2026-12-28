// What the parts of the Convex engine share. Convex keeps documents and knows no SQL. So every table of it stands as a
// live table in a SQLite that is only in memory: SQLite works out the answer, and the rows come from Convex when it asks
// for them. A filter, an order and a limit go along, so only what is needed travels.
#pragma once
#include "far.h"
#include "service.h"
#include "walk.h"

#include <errno.h>
#include <stdarg.h>

// What a value of Convex can be. A field may have several.
enum { IS_NULL = 1, IS_WHOLE = 2, IS_REAL = 4, IS_YES = 8, IS_TEXT = 16, IS_BYTES = 32, IS_LIST = 64, IS_OBJECT = 128, IS_ANY = 255 };

typedef struct {
    // As Convex calls it, and as SQLite does, which takes `userId` and `userid` for the same.
    char *name, *as;
    uint32_t holds;
    // A document may leave it out.
    bool optional;
    // It holds one kind of value and nothing else, which Convex sees to. Then its order is the one that SQL has as well.
    bool sure;
    // What the schema says about it, inside the text that the project keeps, or nothing.
    Json type;
    // The table that its ids belong to, or null.
    char *to;
    // What it holds, as a person reads it.
    char *word;
} Field;

enum { INDEX_PLAIN, INDEX_SEARCH, INDEX_VECTOR };

typedef struct {
    char *name;
    int kind;
    bool staged;
    uint32_t count;
    // The names of its fields. The first one of a search or vector index is what it looks in, and the others narrow it down.
    char **fields;
    uint32_t dimensions;
} Index;

typedef struct Table {
    char *name, *as;
    // The component that has it, or null for the app itself.
    char *component, *path;
    // Files and scheduled functions, which only Convex writes, and which of the two it is.
    bool system, files;
    // The schema names it, and whether every document has to follow that.
    bool planned, checked;
    // What the schema says a document is.
    Json shape;
    Field *fields;
    uint32_t count;
    // The numbers of the fields in the order of their names, which is how Convex sends them.
    uint32_t *sorted;
    Index *indexes;
    uint32_t index_count;
    // How many documents it had when it was looked up.
    uint64_t rows;
    // The number that all of its ids begin with, or zero.
    uint32_t number;
    // Where reading stopped, so that the next page goes on from there.
    struct Plan *plan;
    // All of its documents, for a statement that asks for them again and again, and how often it did.
    struct Held *held;
    uint32_t asked;
    // When its documents were last looked at for their fields.
    int64_t sampled;
    // Every one of them was among those.
    bool all_seen;
} Table;

enum { CHANGE_ADD, CHANGE_PATCH, CHANGE_DELETE };

typedef struct {
    int kind;
    Table *table;
    char *id;
    // The document, or the fields that change, as Convex takes them.
    char *body;
} Change;

// A field, or a kind of value in it, that was only seen far inside of a table.
// Or one that somebody is about to put into the first document, which is only `wished` for until that went well.
typedef struct { char *table, *name; uint32_t holds; bool wished; } News;

typedef struct Function Function;

// A component, by the path that people see and the id that Convex wants.
typedef struct { char *path, *id; } Place;

typedef struct Convex {
    // First, so that a session of this kind is a service as well.
    Service service;
    Session *session;
    // The rows, and the same tables without any, which have the keys, links and indexes that a live table cannot have.
    // What the app asks about tables is answered from the second one.
    Lite rows, shape;
    Table **tables;
    uint32_t count;
    // What the schema of each component says, which the types of the fields point into.
    char **texts;
    uint32_t text_count;
    Place *places;
    uint32_t place_count;
    // The functions of the project, once somebody asked for them, and which lists the app can already read in SQL.
    Function *functions;
    uint32_t function_count;
    bool listed, told_functions;
    // What a function gave back, while it is read like a table.
    Table *answer;
    // When the tables were looked up, in milliseconds.
    int64_t looked;
    // A document had something that its table does not know yet, and everything of that kind so far.
    bool grown;
    // The statement failed for want of a field, and would not again.
    bool wished;
    News *news;
    uint32_t news_count;
    // What Convex calls its own version, for when something of it is missing.
    char version[32];
    // How far the logs were read.
    double log_cursor;
    // How many documents the statement read so far, and whether a filter went without an index.
    uint64_t read;
    bool sifted;
    // How many seconds a busy Convex is asked again, or zero for the usual few.
    int patience;
    // It was said once that a value can never fit its field.
    bool misfit;
    // Only reading is allowed right now.
    bool reading;
    // The rows go into another Convex, so an int64 inside of a list says that it is one, whatever the schema tells here.
    bool marks;
    // A table is made or dropped right now, which changes no documents of the others.
    bool naming;
    // Changes are only tried, so none of them may leave this computer.
    bool trial;
    // Several statements belong together, so nothing may be sent before the last of them.
    bool together;
    // What waits for the end of the transaction, and how many of them are done.
    Change *changes;
    uint32_t change_count, change_room, saved;
    // The documents that a statement is about to change, by their ids.
    struct Held *olds;
    // Why the last request failed, for SQLite, which only keeps a text.
    Result *why;
} Convex;

// ---- convex.c, requests

// One or several functions of Convex, which are asked for together. Several can only be queries.
typedef struct { Buf body; uint32_t count; } Asks;

// Milliseconds that only go forward.
int64_t convex_now(void);

// `args` is an object as JSON. A path that begins with `_system/` is a function of Convex itself.
void convex_add(Asks *a, const char *path, const char *component, const char *args);
// Asks for all of them and points `values` at what each gave, inside of `reply`. A function that failed has nothing there,
// unless it is the only one, whose reason is in `r`. False when nothing came at all.
bool convex_ask(Convex *c, Asks *a, const char *kind, bool read, Buf *reply, Json *values, Result *r);
// The same for a single one.
bool convex_call(Convex *c, const char *kind, const char *path, const char *component, const char *args, bool read, Buf *reply, Json *value, Result *r);
// One more connection to the same deployment, for asking several things at once. `service_disconnect` ends it.
void convex_line(const Convex *c, Convex *line);
// Any other address. Without a body it is only asked for.
/// Whether Convex itself runs the deployment, and not a server of somebody's own.
bool convex_in_cloud(const Convex *c);
bool convex_send(Convex *c, const char *path, const char *body, bool read, Buf *reply, Result *r);
// Writes a text of ours as JSON, or null for none.
void convex_text(Buf *out, const char *text);
// Prints behind what is there.
void convex_say(Buf *out, const char *how, ...) __attribute__((format(printf, 2, 3)));

// Whether the schema of the project is why, and then `r` says so in fewer words.
bool convex_against_schema(const char *why, Result *r);

// ---- convex_values.c, values in both worlds

// What a value is, as one of the above.
uint32_t convex_kind(Json v);
// What a type of the schema allows, and what is inside of it: a field of an object, or what a list or a record holds.
uint32_t convex_holds(Json type);
Json convex_inner(Json type, const char *key, size_t len);
// The table that ids of this type belong to, which the caller frees, or null.
char *convex_link(Json type);
// Gives SQLite a value the way it is read and written by people.
void convex_show(sqlite3_context *to, Json v, const Field *f);
// A nested value as JSON. A number stands there as it is. An int64 does as well where the type allows nothing else, and is
// `{"$integer":"5"}` everywhere else, so that both stay what they are.
void convex_plain(Buf *out, Json v, Json type);
// Writes a value of SQLite as Convex takes it. `old` is what the document has now, whose type is kept where the schema
// leaves it open. False with the reason in `why`.
bool convex_take(Buf *out, sqlite3_value *v, const Field *f, Json old, char *why, size_t room);
// Writes a value of a file as Convex takes it. It is a plain text, 1 when it stands in JSON as it is, or 2 for a text of JSON.
bool convex_read(Buf *out, const char *p, size_t n, int from, const Field *f, char *why, size_t room);
// Whether a type of the schema allows this value, which is written as Convex takes it. Convex also wants an id to belong
// to the table that the schema names, which `ids` decides, or nobody when it is null.
typedef struct { bool (*fits)(void *who, const char *id, const char *table); void *who; } Ids;
bool convex_allows(Json v, Json type, const Ids *ids);
// How SQLite sees any value but a text. `rank` is 1 for numbers, 2 for texts and 3 for bytes. The caller frees `text`.
void convex_scalar(Json v, uint32_t kind, const Field *f, uint8_t *rank, bool *exact, int64_t *whole, double *real, char **text, size_t *len);
void convex_shown(sqlite3_context *to, int count, sqlite3_value **args);
void convex_matches(sqlite3_context *to, int count, sqlite3_value **args);
void convex_real(Buf *out, double v);
void convex_whole(Buf *out, int64_t v);
void convex_bytes(Buf *out, const unsigned char *data, size_t n);
// The bytes that a value like `{"$bytes":"…"}` holds.
void convex_unpack(Buf *out, Json v);
// The text that stands for a field that is not there, when it is taken out or looked for.
extern const char convex_missing[];

// ---- convex_schema.c

// The table as `convex/schema.ts` would have it. One without a schema gets what its documents show.
void convex_script(Buf *out, const Table *t);
// A type as TypeScript has it, such as `v.optional(v.string())`. What stands on lines of its own begins `deep` steps in.
void convex_type_text(Buf *out, Json type, int deep);

// ---- convex_shape.c, tables and what is in them

// Looks up all tables and makes them in both databases.
bool convex_look(Convex *c, Result *r);
void convex_forget(Convex *c);
// Keeps a text for as long as the tables are known, and gives it back.
char *convex_keep(Convex *c, char *text);
// Prints SQL, with `%Q` for a text and `%w` for a name.
void convex_sql(Buf *out, const char *how, ...);
// Makes what a function gave back into the table `temp."the answer"`: a list of objects has a row for each of them.
bool convex_answer(Convex *c, Json value, Json type, Result *r);
void convex_answered(Convex *c);
Table *convex_table(Convex *c, const char *as);
Field *convex_field(const Table *t, const char *name, size_t len);

// Whether somebody else may have changed something since.
bool convex_stale(const Convex *c);
// Says that something was changed.
void convex_touch(const Convex *c);

// Keeps what a document had that its table does not know.
void convex_news(Convex *c, const Table *t, const char *name, size_t len, uint32_t holds);

// ---- convex_table.c, live tables

// Makes all tables in the database that has the rows.
bool convex_live(Convex *c, Result *r);
// Goes through many documents of the tables that this statement names, for fields that nobody has seen yet. True when
// there were some.
// With `whole` every document is looked at, however many there are.
bool convex_dig(Convex *c, const char *sql, bool whole);
// Reads a table without a schema to its end, so that every field and every kind of value in it is known.
bool convex_read_through(Convex *c, const char *table, Result *r);
// Nothing that was known of the documents of this table counts any more.
void convex_unlearn(Convex *c, const char *table);
// Puts a document into a table that is only here.
void convex_hold(Table *t, Json doc);
// Sorts with something at hand to compare by, which macOS wants in another order.
typedef int Compare(const void *a, const void *b, void *who);
void convex_sort(void *all, size_t count, size_t size, Compare *order, void *who);
// Whether a statement begins or ends a transaction.
bool convex_ends(const char *sql);
bool convex_lacking(const char *sql, char **out, const char **wrong);
// Forgets what was read of a table, or of all of them when a statement is over.
void convex_table_drop(Table *t);
void convex_statement_over(Convex *c);
// The document with this id, as the statement that changes it has read it, or nothing.
Json convex_old(Convex *c, const char *id);

// ---- convex_calls.c, functions

// Asks for the functions or the crons when a statement reads one of the lists of them.
bool convex_lists(Convex *c, const char *sql, Result *r);
// Runs `call name({ … })`. False when it is another statement, and `*ok` says how it went.
bool convex_called(Convex *c, Request *q, const Statement *st, Result *r, bool *ok);
bool convex_scripted(Convex *c, Request *q, const Statement *st, Result *r, bool *ok);
bool convex_rows(Convex *c, Request *q, Json value, Json type, Result *r);
bool convex_value(Convex *c, Json one, Json *value, Result *r);
void convex_logs(Convex *c, const Buf *reply);
// `shop.js:list` is `shop:list` for people, and has the path of its component before it.
char *convex_short_name(const char *id, const char *path);
// The name that Convex itself has for a function, or null, and the id of its component.
const char *convex_function_kind(Convex *c, const char *name, const char **path, const char **kind, Result *r);
const char *convex_function_id(Convex *c, const char *name, const char **component, Result *r);

// ---- convex_server.c, the deployment itself

// Asks for the logs, the health and the like when a statement reads one of these lists.
bool convex_server_lists(Convex *c, const char *sql, Result *r);
// Runs one of the functions that begin with `_convex:`. False when the name is another one.
bool convex_command(Convex *c, const char *name, const char *args, Buf *reply, Result *r, bool *ok);
// Those of them that read or write a file on this computer.
bool convex_file_command(Convex *c, const char *name, Json args, Buf *reply, Result *r, bool *ok);
// A path from the text of a statement, or null and why. The caller frees it.
char *convex_path(Json args, const char *name, Result *r);
// A number of JSON, or 0 for anything else.
double convex_number(Json v);
// Backups that are put back, and those that Convex makes by itself.
bool convex_restore_command(Convex *c, const char *name, Json args, Buf *reply, Result *r, bool *ok);
void convex_functions_free(Convex *c);

// ---- convex_live.c, hearing of changes

// Tells the window about every change of the tables whose names come with the statements, until it is stopped.
void convex_hear(Convex *c, Request *q, Result *r);

// ---- convex_change.c, writing

// Notes one change that SQLite asks for, the way `xUpdate` gives it.
bool convex_change(Convex *c, Table *t, int count, sqlite3_value **args, Result *r);
// Sends everything that was noted. Documents that Convex can change together go together.
bool convex_save(Convex *c, Result *r);
void convex_undo(Convex *c);
// Makes or drops a table, which Convex does by itself. False when it is another statement, and `*ok` says how it went.
bool convex_table_made(Convex *c, const char *sql, Result *r, bool *ok);
