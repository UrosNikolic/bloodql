# BOARD-33 Every starter board works in every database

**Steps.** Run every query of the health, slow queries and sales boards on SQLite, PostgreSQL 14 to 19, MySQL 8.0, 8.4 and 9 and ClickHouse 24 and 26, and draw every tile. Then start one in the window.

**Expected.** No query fails and every tile draws.

**Why it exists.** A starter board with an error in it is worse than an empty one.

**Checked by.** `app/board_tests.blood` and `tools/measure.py`
