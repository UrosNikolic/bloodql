// Documents that go into Convex with their own ids and times. Only an import can do that. It takes them as a file, puts
// them beside the table, and shows all of them at once or none.
#pragma once
#include "convex.h"
#include "load.h"

typedef struct Import Import;

// The number of the table that an id belongs to, or zero when it is no id at all.
uint32_t convex_id_number(const char *id, size_t n);
// Whether this is an id that Convex made. Nothing else has the right sum at its end, but for one in 65,536.
bool convex_is_id(const char *id, size_t n);

// `table` is what SQL calls it, with its component in front.
Import *convex_import_new(Convex *c, const char *table);
void convex_import_free(Import *i);
// Whether the ids of this number can go into the table, with the reason when they cannot.
bool convex_import_fits(Import *i, uint32_t number, char *why, size_t room);
// The number that this table has once the import is done, or zero when the import leaves it alone.
uint32_t convex_import_number(const Import *i, const char *table);
// Ids of these documents point at another table that is empty here. It gets the number that they need, when no table with documents has it.
bool convex_import_wish(Import *i, const char *table, uint32_t number);
// Takes the next documents, one after another as JSON.
bool convex_import_rows(Import *i, const Load *l, Result *r);
// Shows all of it, or throws it away.
bool convex_import_end(Import *i, bool keep, Result *r);
// One request about the import `id`, or about a new one. All of them can be asked again, and an import can wait for its turn.
bool convex_import_ask(Convex *c, const char *id, const char *method, const char *what, const char *body, Buf *reply, Result *r);
// Tells Convex to forget an import, also when the person stopped everything. True when it was too late for that.
bool convex_import_forget(Convex *c, const char *id);
// Says why an import failed, in words that fit here.
bool convex_import_failed(Json error, Result *r);
