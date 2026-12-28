# GUARD-15 Real databases are asked for hidden columns at random

**Steps.** Run `python3 tools/guessing.py`. It puts random statements together, takes those that the check lets through, and runs them on SQLite, PostgreSQL, MySQL, ClickHouse and SQL Server.

**Expected.** Nothing of a hidden value ever comes back in a column that is not hidden. Enough of the statements gave rows for that to mean something.

**Why it exists.** Lists of tricks miss the ones nobody thought of. The first run found six, such as `select salary '' from users`.

**Checked by.** `tools/guessing.py`
