// Rows that come out of a file one after another, whatever kind of file it is.
#pragma once
#include "flow.h"

enum { FORM_SCRIPT = FORM_SQL };
// Date orders, as they are found in a file. The usual one is year, month, day.
enum { ORDER_YEAR, ORDER_DAY, ORDER_MONTH };
// For JSON in the same place, that a text is one, also when it looks like a list or an object.
enum { TEXT_IS_TEXT = 9 };
// How the letters of a text file are stored.
enum { CODE_UTF8, CODE_WINDOWS, CODE_WIDE_LITTLE, CODE_WIDE_BIG };

typedef struct Source Source;
struct Source {
    char *path;
    uint32_t form;
    // For a CSV, the letter between values, whether the first line has no names, and whether numbers have a comma for a point.
    char apart;
    bool bare, comma;
    // The rows come from one Convex into another one, so every value says itself what it is.
    bool exact;
    int code;
    // Which sheet of a workbook, and the names of all of them, one on each line.
    char *sheet, *sheets;
    // What the columns are called, and what they hold where the file says so. Reading sets them before the first row.
    uint32_t columns;
    char **names, **types;
    // The row at hand. A CSV can have more or fewer values than there are columns.
    Cell *cells;
    uint32_t count, room;
    uint64_t line;
    // What is wrong with this one row, or null.
    const char *odd;
    char why[160];
    // Gets each row, and ends the reading by returning false.
    bool (*row)(Source *s, void *arg);
    void *arg;
    // Why the file cannot be read any further.
    char *problem;
    uint64_t size, at;
    // How many rows there are, for a file that says so.
    uint64_t total;
    _Atomic uint64_t *seen;
    // Turns true when somebody stops the work, for rows that can take long to arrive.
    const volatile bool *ends;
    bool stopped;
    Buf text;
    void *own;
    // Takes the statements when the file is SQL.
    struct Script *script;
};

// Reads the whole file. False when it could not be read, with the reason in `problem`.
bool source_read(Source *s);
void source_free(Source *s);
bool source_fail(Source *s, const char *why);
void source_columns(Source *s, uint32_t n);
void source_name(Source *s, uint32_t i, const char *name, size_t len);
void source_room(Source *s, uint32_t n);
// Hands on the row at hand. False when nobody wants more.
bool source_row(Source *s);
// Works out what kind of file it is, and how a text file is written, from its first bytes.
void source_guess(Source *s, bool names_known);

// The readers of files that are no text.
bool book_read(Source *s);
bool parquet_read(Source *s);

const char *json_over(const char *p, const char *end, int deep);
bool is_json(const char *p, size_t n);
void json_text(Buf *o, const char *p, size_t n);
// One letter as UTF-8.
void letter_add(Buf *o, uint32_t v);
// The text of a JSON string without its quotes.
void json_plain(Buf *o, const char *p, size_t n);

// What each column seems to hold, for the table that the rows could go into.
typedef struct {
    uint64_t values, nulls, whole, exact, real, truth, dates[3], stamps[3], moments[3], json, list, uuid, bytes, longest;
    int digits, scale, said;
    bool fine;
    // The numbers begin with zeros, as a code or a phone number does.
    bool zeros, twins;
    // Every value so far, to see whether it could be the key.
    uint64_t *seen;
    size_t slots;
} Guess;

void guess_add(Guess *g, const Source *s, uint32_t column);
// A word such as `whole`, `exact 10 2`, `date 1` or `text`, and how many values do not fit it.
void guess_word(const Guess *g, char *out, size_t room, uint64_t *misfits);
void guess_free(Guess *g);

// Reads a date in one of the orders, and a time after it when there is one. `kind` becomes KIND_DATE, KIND_STAMP
// or KIND_MOMENT, and `out` gets it the usual way, at least 40 bytes.
bool read_when(const char *p, size_t n, int order, int *kind, char *out);
size_t read_number(const char *p, size_t n, bool comma, bool zeros, char *out);
int read_truth(const char *p, size_t n, bool numbers);
bool is_uuid(const char *p, size_t n);
