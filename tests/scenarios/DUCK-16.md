# DUCK-16 One schema is made to match another one and keeps its rows

**Steps.** Compare two schemas that differ in tables, columns, rules, indexes, views, sequences, macros and types, and run what the comparison writes.

**Expected.** A second comparison finds nothing. The rows that were there are still there.

**Checked by.** `app/duck_compare_tests.blood`, on files in the lab folder.
