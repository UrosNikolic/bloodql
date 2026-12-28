# MSSQL-11 SQL Server row edits

**Steps.** Change text containing quotes and trailing spaces. Try again without a key. Try blank dates and numbers. On a disposable SQL Server set the date format to day first. Insert, edit and delete a row with a date as the key, a second date and an amount of money.

**Expected.** Bind the new and old values separately. Include the length in the check for concurrent edits. Never change or delete an existing row without a key. Reject blanks that would become zero or a date in 1900. Keep 2 January as 2 January and preserve all four decimal places.

**Checked by.** `app/tsql_tests.blood` and `app/sqlserver_tests.blood`
