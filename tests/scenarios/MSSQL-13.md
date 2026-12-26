# MSSQL-13 Import across the SQL Server row limit

**Steps.** On a disposable SQL Server, import 1,001 rows from CSV, then count and merge a file with an existing key and a new key above 2^53. Import a script with a variable, a quoted line containing GO and a second batch that fails. Correct it and retry.

**Expected.** The first file fits in one transaction. The preview reports one new row. The merge updates the existing row, adds the other and preserves the exact key, Unicode and apostrophe. The failed script rolls back both batches. The successful one keeps the quoted GO as text.

**Checked by.** `app/sqlserver_tests.blood`
