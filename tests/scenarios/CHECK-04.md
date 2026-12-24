# CHECK-04 The databases agree with every mark

**Steps.** Take right queries for PostgreSQL 14 and 19, MySQL 8.0 and 9, ClickHouse and SQLite. Mistype every name in them, one at a time. Ask the database about each and compare.

**Expected.** Whatever the database accepts has no mark. At least half of what it refuses is marked before it is asked.

**Checked by.** `app/check_tests.blood`
