# MSSQL-15 Manual transactions, schema changes and cancellation

**Steps.** On the disposable SQL Server, run a change in a BEGIN and END block under manual commit. Try a duplicate key and check the first change before rolling back. Rename a column, try an unrelated procedure in a managed transaction, stop a slow statement and read the renamed column. Update one row with a trigger that inserts two more.

**Expected.** The block leaves a transaction open. The renamed column has its original value. BloodQL accepts the generated rename, refuses the unrelated procedure and remains usable after cancellation. Only the edited row counts towards the expected number of changes.

**Checked by.** `app/sqlserver_tests.blood`
