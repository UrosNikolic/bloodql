# DUCK-13 A table goes into every other database and comes back as it was

**Steps.** Copy a table with every type from DuckDB to PostgreSQL, MySQL, MariaDB, SQLite and ClickHouse, and back.

**Expected.** The rows are the same. What another database cannot hold is said before the copy starts.

**Checked by.** `app/duck_load_tests.blood`, on files in the lab folder.
