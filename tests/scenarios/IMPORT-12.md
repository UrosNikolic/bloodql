# IMPORT-12 Rows go into a table that is there, in the window

**Steps.** Choose Import below an open table, with a file that uses semicolons, German numbers and one unknown column.

**Expected.** The columns are matched, the unknown one is left out, and a column with a default gets it.

**Checked by.** `bin/measure`
