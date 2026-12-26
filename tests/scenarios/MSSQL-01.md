# MSSQL-01 SQL Server links and connection settings

**Steps.** Paste `mssql://` and `sqlserver://` links, save a connection, switch engines and import a `sqlsrv` entry.

**Expected.** Keep the host, port and database. Default to port 1433 and full certificate checks. Copy neither the password nor local paths into links. Clear the server certificate on a switch to SQLite.

**Checked by.** `app/sqlserver_tests.blood`
