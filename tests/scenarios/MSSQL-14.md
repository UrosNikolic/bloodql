# MSSQL-14 Read-only batches

**Steps.** Start a read-only SQL Server connection with `SET LOCK_TIMEOUT 5000` and read `@@LOCK_TIMEOUT`. Try the same command as a query. Ask for SELECT INTO, a change after a CTE, a sequence value, a second statement, a server file function and a change of session state in read mode.

**Expected.** The session waits at most five seconds for locks. BloodQL refuses the change as a query and blocks the other requests before sending them to the server.

**Checked by.** `app/sqlserver_tests.blood`
