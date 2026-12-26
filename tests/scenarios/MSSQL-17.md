# MSSQL-17 A read that SQL Server ends to break a deadlock is asked again

**Steps.** Read the list of tables over and over while other sessions make and drop tables.

**Expected.** The list always comes. A change is never sent twice.

**Why it exists.** SQL Server picks one of two sessions that wait for each other and ends it with error 1205, and that could be the one that only reads.

**Checked by.** The tests of `app/sqlserver_tests.blood` that run beside each other
