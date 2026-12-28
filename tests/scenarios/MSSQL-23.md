# MSSQL-23 What an agent reads is taken back

**Steps.** Ask an agent for rows of SQL Server. Look at the open transactions while it reads and after it. Stop a long read early. Then ask it for `select … into` and for a `create table`.

**Expected.** Every read of an agent runs in a transaction that is taken back, also one that stops early. Nothing stays open. The two changes are refused.

**Why it exists.** SQL Server has no transaction that can only read, so the check of the words was the only guard.

**Checked by.** `app/sqlserver_tests.blood`
