# MSSQL-08 SQL Server pages

**Steps.** Sort a table with a composite primary key on a different column. Read forwards and backwards.

**Expected.** Use the whole key to break ties. Use TOP on the first page and OFFSET and FETCH on later pages.

**Checked by.** `app/tsql_tests.blood`
