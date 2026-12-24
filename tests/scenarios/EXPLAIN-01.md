# EXPLAIN-01 Every engine says how it runs a statement

**Steps.** Ask Postgres 14 and 19, MySQL 8.0 and 9, ClickHouse 24 and 26 and SQLite for the plan of a join with groups. Measure it where the engine can.

**Expected.** The plan is a tree everywhere. Measured ones have a time for every step, a slowest step and the real number of rows.

**Checked by.** `app/explain_tests.blood`
