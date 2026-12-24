# EXPORT-12 All rows of a query are written

**Steps.** Run a query that returns more rows than are shown, and export all of them.

**Expected.** The query runs once more, only reading, and the file has every row.

**Checked by.** `bin/measure`
