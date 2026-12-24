# FILTER-06 every engine finds the rows that were asked for

**Steps.** Fill a small table with awkward values on PostgreSQL 14 and 19, MySQL 8.0 and 9, ClickHouse 24 and 26 and SQLite. Ask each condition and compare the rows with a list made by hand.

**Expected.** All engines return the same rows. A percent sign or an underline in a value is only itself.

**Checked by.** `app/where_tests.blood`, tagged lab
