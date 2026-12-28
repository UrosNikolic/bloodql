# MSSQL-50 A new row starts where a value can go

**Steps.** Open a table whose first column is an identity, add a row and type at once. Do it again from a column further to the right

**Expected.** The text goes into the first column that takes one, both times. Nothing says that SQL Server writes the id itself

**Why it exists.** The new row started on the id, and the first thing somebody typed was refused.

**Checked by.** `MSSQL-50` in `app/sqlserver_tests.blood`, and by hand
