# DUCK-09 A table without a key is paged through, and its rows are found by all they hold

**Steps.** Page forwards and backwards through a table with empty values, sorted both ways, and jump to its end.

**Expected.** Every row comes once, in the same order from both sides.

**Why it exists.** DuckDB puts empty values last in both directions.

**Checked by.** `app/duck_hand_tests.blood`, on files in the lab folder.
