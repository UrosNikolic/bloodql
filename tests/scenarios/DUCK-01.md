# DUCK-01 A DuckDB file is read, changed all or nothing, and mistakes say where they are

**Steps.** Open a DuckDB file. Read rows, run two changes of which the second fails, and run a query with a misspelled column.

**Expected.** The rows come with their types. The first change is not kept when the second one fails. The mistake is marked at its place in the query.

**Why it exists.** DuckDB speaks another SQL than SQLite in places, so everything the app sends is tried on a real file.

**Checked by.** `app/duck_tests.blood`, on files in the lab folder.
