// Rows that go straight to a file while they arrive, so any number of them fits.
#pragma once
#include "pack.h"
#include <stdatomic.h>

enum { FORM_CSV, FORM_TSV, FORM_JSON, FORM_LINES, FORM_MARKDOWN, FORM_SQL, FORM_EXCEL, FORM_PARQUET, FORMS };
enum { KIND_TEXT, KIND_WHOLE, KIND_REAL, KIND_EXACT, KIND_BOOL, KIND_JSON, KIND_DATE, KIND_STAMP, KIND_MOMENT, KIND_BYTES, KIND_NESTED, KIND_BITS };

typedef struct Flow Flow;

// One way to write rows down. `row` gets them one at a time, with their values in `cells`.
typedef struct { const char *data; size_t len; bool null, raw; uint8_t is; } Cell;

// What a value of Convex is, where its column does not say so. `data` has the plain text of it.
enum { IT_IS_AS_USUAL, IT_IS_ABSENT, IT_IS_TEXT, IT_IS_NUMBER, IT_IS_WHOLE, IT_IS_DIGITS, IT_IS_TRUTH, IT_IS_BYTES, IT_IS_JSON };

typedef struct {
    bool (*begin)(Flow *f, const Result *r);
    bool (*row)(Flow *f, const Result *r);
    bool (*end)(Flow *f, const Result *r);
    void (*drop)(Flow *f);
} Form;

struct Flow {
    const Form *form;
    uint32_t which;
    // Which SQL is written, as 'p', 's', 'm', 't', 'c' or 'r', and the table as it is written there.
    char engine;
    char *path, *part, *name;
    int fd;
    // Nothing is written, and what would be stays in `out`.
    bool shown;
    Buf out;
    uint64_t written;
    // The row that is coming in. Its values lie one after another in `row`.
    Buf row;
    Cell *cells, *coming;
    size_t *starts;
    uint32_t columns;
    // Which columns of the answer are written, or null for all, and what they are called and hold.
    uint32_t *pick, picks;
    // What those were called before it began anew, since their places may be others now.
    char **picked;
    char **names, **types;
    uint8_t *kinds;
    // How a CSV is written, and what stands before the first statement of SQL.
    char apart;
    bool bare;
    // Both ends of a way into another database are Convex, so nothing has to be put into other words.
    bool exact;
    char *head;
    uint64_t rows;
    // How much the statement has that is being written.
    size_t said;
    // Why nothing more can be written, and something worth knowing about what was.
    char *problem, *note;
    void *own;
    // For whoever watches from another thread.
    _Atomic uint64_t *seen_rows, *seen_bytes;
};

extern const Form sheet_form, parquet_form;
// What the value in this column of the row is, which in Convex may be something else in every document.
int flow_kind(const Flow *f, uint32_t column);

Flow *flow_new(uint32_t which, char engine, const char *path, const char *name);
// Only these columns of the answer. None means all.
void flow_pick(Flow *f, const uint32_t *columns, size_t n);
void flow_free(Flow *f);
// The rows start again, with these columns.
void flow_columns(Flow *f, uint32_t columns);
// Begins anew, since the rows turned out to have more to them. False when somebody else has some of them already.
bool flow_again(Flow *f);
void flow_value(Flow *f, Result *r, const char *data, size_t len, bool null);
// Finishes the file and gives it its name, or takes it away when `ok` is false. The answer then tells about the
// file instead of holding rows.
void flow_end(Flow *f, Result *r);

// The end of what is only shown.
void flow_show(Flow *f, Result *r);

bool flow_fail(Flow *f, const char *why);
// Hands bytes to the file, which happens in big pieces.
bool flow_push(Flow *f);
int kind_of(const char *type);
// The same for a database, given as `engine` above.
int kind_in(const char *type, char engine);
bool is_truth(const Cell *c);
bool plain_number(const char *p, size_t n);
// Days since 1970 of a date such as 2026-12-24, and what follows it.
bool read_date(const char *p, size_t n, int64_t *days, size_t *used);
// Microseconds since 1970 of a date with a time. `zone` says that it had one, which is taken off.
bool read_stamp(const char *p, size_t n, int64_t *micros, bool *zone);
