# MSSQL-03 Read and save on SQL Server

**Steps.** On a disposable SQL Server as described in `docs/SETUP.md`, read a long value, Unicode, binary, a large integer, a decimal, the limits of both money types and a time whose UTC date falls in the next year. Save two edits together with a stale row in the second. Inspect the table and run queries through MCP.

**Expected.** Keep every digit, character and time zone offset. A failed edit rolls back the first one. Show the foreign key. Agents can read the original row and cannot run a change with read access.

**Checked by.** `app/sqlserver_tests.blood`
