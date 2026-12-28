# MSSQL-09 SQL Server editor and dashboard parameters

**Steps.** Use names in brackets, comments inside comments, GO between batches and strings that look like parameters. Supply text, numbers, bits and a null. Bind a row count in TOP, OFFSET and FETCH NEXT. Declare a variable and select it after a semicolon. Follow that batch with two independent queries.

**Expected.** Split the batches and bind only the actual parameters. Keep the contents of strings and names intact. Bind each row count as an integer. Run the declaration and its query together, then run the independent queries separately.

**Checked by.** `app/tsql_tests.blood`
