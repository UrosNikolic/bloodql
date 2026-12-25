# PLACES-01 A database is made, renamed and deleted on every server

**Steps.** On PostgreSQL 14 and 19, MySQL 8.0, 8.4 and 9, and ClickHouse 24 and 26, make a database with a quote and a space in its name, rename it where the server can do that, and delete it.

**Expected.** The list shows it under the name it has at each step, and no longer once it is deleted.

**Checked by.** app/ops_tests.blood
