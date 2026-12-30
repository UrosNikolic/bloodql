# DUCK-05 A rule leaves the script of a table, wherever it stands

**Steps.** Take away a check, a link, a unique rule and a key, written beside a column and at the end of the table.

**Expected.** Only that rule is gone from the script.

**Why it exists.** DuckDB cannot drop most rules. The table is written again without them.

**Checked by.** `app/changes_duck.blood`, on files in the lab folder.
