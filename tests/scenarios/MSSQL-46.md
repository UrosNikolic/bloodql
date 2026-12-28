# MSSQL-46 A connection string is pasted as it is

**Steps.** Paste connection strings of .NET, ODBC and Java where a link goes, with values in quotes and braces that hold semicolons, with a port behind a comma, an instance, a domain, and with `TrustServerCertificate`. Paste the ones of PostgreSQL and MySQL that look alike, and texts that are no connection

**Expected.**

- Host, port, database, user, password and encryption arrive in the right fields.
- A semicolon inside a value never begins a setting of its own.
- The connection is always encrypted, also when the string says otherwise. It only stops checking the certificate then.
- Named pipes, LocalDB and half a string are not taken for a connection.

**Checked by.** `app/sqlserver_tests.blood`
