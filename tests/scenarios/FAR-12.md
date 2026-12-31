# FAR-12 A file on a computer with an old SQLite

**Steps.** Open a SQLite file over SSH on computers whose SQLite is 3.31, 3.34 and 3.37, as Ubuntu 20.04, Debian 11, RHEL 9 and Ubuntu 22.04 have it. The file has tables with and without row ids, a view, indexes, a trigger and virtual tables. Look at the list, the map, the sizes and the page of everything in it. Change a row.

**Expected.** Every answer is the one a new SQLite gives. The change is saved, and nothing else is in the file afterwards.

**Why it exists.** Before 3.37 SQLite had no list of its tables, so the test of the connection was green and opening it said "no such table: pragma_table_list". Before 3.39 it wants a group before `having`, so no table opened.

**Checked by.** `app/far_tests.blood`, through `tools/private.py far`
