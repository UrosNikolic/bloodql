# ADVICE-01 Suggestions name what an index or table needs

**Steps.** Make a table with indexes that repeat each other, one that nothing reads, a link without an index and many deleted rows. Look at its structure. On the oldest and newest Postgres and MySQL, and on SQLite.

**Expected.** Each of them is named once, with the numbers it is based on and since when they were counted. Indexes that sort the other way, cover part of the rows or keep values unique are never called repeated.

**Why it exists.** Deleting an index because of wrong advice can make a real server slow.

**Checked by.** `app/objects_tests.blood`
