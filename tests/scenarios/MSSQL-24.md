# MSSQL-24 Pages of SQL Server go on from the last row

**Steps.** Open a table with a key of two columns and a million rows. Scroll far down, jump to the end and go back up. Then open a table without a key and a view.

**Expected.** A page starts behind the last row by its key, in both directions, and comes as fast at the end as at the start. A table without a key is never sorted as a whole for one page.

**Why it exists.** Every page counted all rows before it, and a table without a key was sorted by all of its columns.

**Checked by.** `app/tsql_tests.blood`
