# PLAN-02 What real databases wrote runs in all four of them

**Steps.** Dump schemas with pg_dump, mysqldump, ClickHouse and the shell of SQLite. Have the SQL of each written for PostgreSQL, MySQL, SQLite and ClickHouse, and run it in an empty database.

**Expected.** It runs without a change, and every table and link is there. What a database cannot have, such as a default of another one, stands beside the column as a comment.

**Checked by.** `tools/planning.py`
