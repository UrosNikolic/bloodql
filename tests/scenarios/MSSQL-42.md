# MSSQL-42 A SQL Server that only takes strict encryption

**Steps.** Start `ms25s`, a SQL Server 2025 that hangs up on everybody who is not encrypted from the first byte, which is TDS 8. Connect to it with nothing more than host, user and password. Run every other SQL Server test against it as well

**Expected.**

- It connects without being told what kind of server it is.
- `sys.dm_exec_connections` calls the session encrypted and names version 8 of the protocol.
- Everything else works as on the servers that take the older way.
- When neither way works, the reason shown is the one of the way the server speaks.

**Checked by.** `app/sqlserver_tests.blood`
