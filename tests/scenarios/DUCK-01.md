# DUCK-01 A DuckDB file opens like a SQLite file

**Steps.** Open a file ending in `.duckdb` that has a second schema, a foreign key and a view. Look through the tables, change a value and save, and let an agent read, try to change and try to read a file of the computer.

**Expected.** Tables and views are listed under their schemas. The change is saved. The agent can read, and can neither change anything nor reach other files. Pages that are not built for DuckDB say so.

**Why it exists.** DuckDB speaks another SQL than SQLite in places, so what the app sends has to be checked against it.

**Checked by.** `app/duck_tests.blood`, which needs libduckdb and runs with `blood test app/duck_tests.blood --tag duckdb`.
