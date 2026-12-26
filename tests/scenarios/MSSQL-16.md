# MSSQL-16 Row limits and an idle disconnect

**Steps.** On a disposable SQL Server, limit a large query to three rows and ask the same session for its number. Bind 2,098 parameters, then one more. End that session from a second connection. Ask for a single number on the original connection.

**Expected.** BloodQL marks the three rows as part of a larger result. The last parameter fits exactly. BloodQL rejects the extra one before sending it. The next read works, and a read after the disconnect starts a new session.

**Checked by.** `app/sqlserver_tests.blood`
