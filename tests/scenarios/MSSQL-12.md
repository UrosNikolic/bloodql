# MSSQL-12 SQL Server change previews

**Steps.** Preview UPDATE and DELETE with a limit, a nested condition and an OUTPUT clause.

**Expected.** Bound the count with TOP. Identify an unrestricted update and decline to estimate when OUTPUT changes the statement.

**Checked by.** `app/tsql_tests.blood`
