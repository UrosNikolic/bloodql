# DUCK-15 Tables that point at each other are written again in an order DuckDB takes

**Steps.** Change the target of a link that other tables use.

**Expected.** The tables are written again from the inside out, in one change.

**Checked by.** `app/compare_duck.blood`, on files in the lab folder.
