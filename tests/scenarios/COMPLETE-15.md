# COMPLETE-15 A from without a table offers columns

**Steps.** Ask for suggestions inside `extract(year from |)` and `trim(both from |)`, and after `is distinct from`.

**Expected.** Columns are offered, and no tables.

**Why it exists.** Every `from` was taken for the start of a list of tables.

**Checked by.** `app/complete.blood`
