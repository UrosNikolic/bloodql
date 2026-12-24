# CROSS-02 A copied table keeps its keys

**Steps.** Write the statement for a new table with a key of two columns, for each database.

**Expected.** The key has both columns in their order. ClickHouse sorts by them. Columns that may be empty say so.

**Checked by.** `app/crossing.blood`
