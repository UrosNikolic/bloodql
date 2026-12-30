# DUCK-06 A table takes every change, also with an index, a trigger or a rule in the way

**Steps.** Rename, retype, add, drop and require columns, change defaults, notes, keys, checks and links, on plain tables and on tables that have indexes, triggers and rules.

**Expected.** Every change arrives and no row is lost. What DuckDB cannot do is said before anything runs.

**Checked by.** `app/duck_tests.blood`, on files in the lab folder.
