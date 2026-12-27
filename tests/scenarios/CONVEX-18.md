# CONVEX-18 A new document says what it needs

**Steps.**

1. Open a table that has a schema and press Add row.
2. Look at `_id`, at a field that every document has to have, and at an optional one.
3. Press Review without filling anything in.
4. Fill in all but one of the needed fields and press Review again.
5. Fill in the last one and save.
6. Duplicate a row, and add an empty row to a table without a schema.

**Expected.** `_id` says "by Convex", needed fields say "needed" and optional ones "unset". Review names what is missing and selects the first of it. After the last one the document is saved with an id of its own. A table without a schema takes an empty document.

**Checked by.** By hand with `tools/convex.py` for what is saved
