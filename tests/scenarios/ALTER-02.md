# ALTER-02 Changing a Postgres table

**Steps.** Rename, add and drop a column, change a type, a default, a note and whether a value is required, and add an index, all at once. Then do it again with a mistake at the end. On PostgreSQL 14 and 19.

**Expected.** With the mistake nothing changes at all. Without it the server describes exactly what was asked for, and the rows are still there.

**Checked by.** `app/changes_tests.blood`
