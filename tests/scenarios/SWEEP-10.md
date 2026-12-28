# SWEEP-10 Finds what uses a document or a file

**Steps.** On Convex choose Find where it is used in the menu of an `_id`, of a field that holds an id, and of a file in `_storage`. Press Find. Use an id that stands in a field, one that stands inside a list of objects, and one that nothing uses. Pick a match. Then type another word.

**Expected.** The title says what is looked for. Every document that holds the id is listed, also when it stands inside a list or an object. The document itself is not. Where nothing holds it, that is what it says. A match opens its table with only the rows that use the id. After typing something else it is the usual search again.

**Why it exists.** Convex lets a document or a file go while others still point at it, and the search for whole values missed ids inside lists.

**Checked by.** `tools/convex_window.py`
