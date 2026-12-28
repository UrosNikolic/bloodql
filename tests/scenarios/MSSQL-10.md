# MSSQL-10 SQL Server filters

**Steps.** Filter text with wildcard characters, a date with a time and a bit column. Reopen the filter. Search for a year and month, then for a word.

**Expected.** Escape the wildcard characters, include the whole day and restore all three choices. Match the date as the grid shows it and skip money columns for a word.

**Checked by.** `app/tsql_tests.blood`
