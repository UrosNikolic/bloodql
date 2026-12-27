# MSSQL-55 A procedure that is called by its name alone

**Steps.** Send `dbo.close_month`, `xp_cmdshell '…'` and others without `EXEC` among statements that belong to one transaction. Send ordinary statements, a label and a query in brackets the same way.

**Expected.** The procedures are refused, since nobody can tell what they do to the transaction. The others run.

**Why it exists.** SQL Server runs the first word of a batch as a procedure, and the check only looked for `EXEC`.

**Checked by.** `app/sqlserver_safety_tests.blood`
