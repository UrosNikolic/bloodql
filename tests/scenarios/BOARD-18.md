# BOARD-18 A picked day, a text and no choice work in every database

**Steps.** Ask PostgreSQL 14 and 19, MySQL 8.0 and 9, and ClickHouse 24 and 26 for rows since a day, with a country, with All, and with a text that tries to be SQL.

**Expected.** Each gives the right number of rows, and the text that tries to be SQL matches nothing.

**Why it exists.** Every database has its own way of taking parameters.

**Checked by.** `app/board_tests.blood`
