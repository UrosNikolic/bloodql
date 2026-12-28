# MSSQL-52 An import waits for a table somebody else has

**Steps.** Lock a table of SQL Server in another session and import a file of 20 MB into it. Stop it after a moment. Import again, and give the table free after more than ten seconds.

**Expected.** Stop ends it at once, and nothing of the file is in the table. The second import waits and then brings in every row.

**Why it exists.** After ten seconds it said that the connection had ended, although somebody else only had the table for a while.

**Checked by.** `MSSQL-52` in `app/sqlserver_tests.blood`
