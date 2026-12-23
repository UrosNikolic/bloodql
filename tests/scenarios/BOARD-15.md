# BOARD-15 What is picked in a filter reaches the query as a parameter and never as SQL

**Steps.** Read a board with a date, a list and a query as filters. Pick a text that tries to be SQL.

**Expected.** The text travels as a parameter for PostgreSQL, MySQL, SQLite and ClickHouse. Names in texts, comments and casts are left alone, and a part in [[ ]] goes away while its filter says All.

**Why it exists.** A filter must never be a way in.

**Checked by.** `app/filters.blood`
