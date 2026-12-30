# DUCK-14 A script means the same in another schema

**Steps.** Move the script of a table with links, sequences, types and defaults to another schema.

**Expected.** Every name in it points at the new schema, and texts stay untouched.

**Checked by.** `app/compare_duck.blood`, on files in the lab folder.
