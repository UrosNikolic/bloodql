# MSSQL-04 SQL Server catalogue names

**Steps.** Look up a table whose name contains a quote and a closing bracket. Omit its schema. On a disposable SQL Server, inspect a table with a default as a reader with SELECT alone, then as the owner.

**Expected.** Bind schema and table separately. Use dbo by default. Keep generated columns out of edits and ignore filtered or disabled indexes when choosing a row key. Show the columns to both users, but offer a script only when the default expression is visible.

**Checked by.** `app/sqlserver_catalog_tests.blood` and `app/sqlserver_tests.blood`
