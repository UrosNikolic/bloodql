// What the parts of the Cloudflare D1 engine share. D1 is SQLite behind the web API of Cloudflare. Every request is a
// journey of its own that takes far longer than the work in the database, so what can go together goes together.
#pragma once
#include "read.h"
#include "web.h"

enum { D1_PARAMS = 100, D1_SQL = 100000 };
// The largest whole number that Cloudflare does not round, since its answers go through JavaScript.
#define D1_SAFE 9007199254740991LL

// How many waiting questions go along with one.
enum { D1_ALONG = 4 };

typedef struct {
    Web web;
    Address address;
    // What runs now has to happen, also when the person stopped everything else.
    bool forcing;
    // What is on its way is waited for, also when the person stops, since what comes after has to know whether it happened.
    bool held;
    // Answers to what still waits, which came along with an earlier one. `kept_for` has the ticket of each.
    Buf kept;
    uint64_t kept_for[D1_ALONG + 1];
} D1;

// From here on, or no longer, what is sent is waited for. A stop then counts before the next one.
void d1_hold(Session *s, bool on);

// Each fills the answer and returns false.
bool d1_fail(Result *r, uint32_t status, const char *code, const char *why);
bool d1_invalid(Result *r);

// ---- d1_sql.c, the text of a statement

typedef struct {
    // Which values are numbers.
    bool numbers[D1_PARAMS];
    // It puts rows in, changes them or takes them out.
    bool changes;
    // It is a query, which can stand inside another one.
    bool query;
} D1Looks;

const char *d1_space(const char *p);
const char *d1_word(const char *p);
// Writes the statement the way D1 takes it. False, with the reason in the answer, when D1 would refuse it or when it
// does more than reading while `read` is set.
bool d1_sql(const Statement *st, bool read, Buf *out, D1Looks *looks, Result *r);
// How long a statement is without what ends it.
size_t d1_length(const char *sql);
// A number as JSON, or as a text when it is none.
void d1_number(Buf *out, const char *p, size_t n);
// Whether an earlier statement of this request drops the thing.
bool d1_dropped_earlier(const Request *q, uint32_t at, const char *type, const char *name);

// ---- d1.c, requests and answers

// The statements of one request, which happen all together or not at all. After every change stands a question for how
// many rows it changed, because the number that Cloudflare gives also counts what triggers did.
typedef struct {
    Buf body;
    // One byte for each statement, which is 1 for such a question.
    Buf asks;
    uint32_t count;
} D1Batch;

// `at` is the number of the statement, which a conflict is reported with.
bool d1_add(D1Batch *b, const Statement *st, uint32_t at, bool read, Result *r);
bool d1_add_sql(D1Batch *b, const char *sql, Result *r);
void d1_join(D1Batch *b, const D1Batch *more);
void d1_drop(D1Batch *b);
// Sends everything. Without a request only the number of rows that the last statement changed is wanted.
bool d1_send(Session *s, D1Batch *b, Request *q, uint32_t from, bool force, Result *r);
// The rows of one question.
bool d1_ask(Session *s, const Statement *st, Result *r);

// ---- d1_rebuild.c and d1_load.c

bool d1_rebuild(Session *s, Request *q, Result *r);
extern const struct Loader d1_loader;
