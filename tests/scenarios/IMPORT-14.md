# IMPORT-14 Updating many rows from a file is quick

**Steps.** Import 60,000 rows of which half are in the table already, into PostgreSQL, MySQL and SQLite. Do it with a million by hand, with `--large 1000000`.

**Expected.** The rows are counted and brought in within a few seconds. When only the time is over, the check runs once more and says so, because a server on a busy disk can stop for many seconds even to create an empty table. A wrong result never gets a second try.

**Checked by.** `tools/matching.py`
