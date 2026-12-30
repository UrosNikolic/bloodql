# DUCK-04 Everything in a DuckDB file is listed, and says what it is

**Steps.** Open a file with several schemas, tables, views, sequences, macros, types, triggers, indexes and attached files.

**Expected.** All of it is in the list. Every page shows columns, rules, notes and the script, and the script makes the same thing again.

**Checked by.** `app/duck_tests.blood`, on files in the lab folder.
