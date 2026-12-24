# IMPORT-14 Updating many rows from a file is quick

**Steps.** Import 60,000 rows of which half are in the table already, into PostgreSQL, MySQL and SQLite. Do it with a million by hand, with `--large 1000000`.

**Expected.** The rows are counted and brought in within a few seconds.

**Checked by.** `tools/matching.py`
