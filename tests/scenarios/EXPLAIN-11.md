# EXPLAIN-11 Every step of real plans is explained

**Steps.** Ask for the plans of more than twenty statements on PostgreSQL 14 and 19, MySQL 8.0 and 9, ClickHouse 24 and 26 and SQLite. They use every kind of join, set operation, grouping, window, recursion and change.

**Expected.** Every step in them has a sentence that says what it does. More than 400 steps are looked at.

**Checked by.** `app/steps_tests.blood`
