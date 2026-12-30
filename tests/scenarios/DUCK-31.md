# DUCK-31 A long query stops when it is told to

**Steps.** Start a query, a table made from a query and a sort that would take hours. Stop each one after a moment and run something short.

**Expected.** Each stops within a second and a half. Nothing of the table is left, and the short query answers.

**Checked by.** `app/duck_tests.blood`, on files in the lab folder.
