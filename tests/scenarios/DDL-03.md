# DDL-03 A list with brackets in it

**Steps.** Read a table whose default is a list of lists on Postgres and ClickHouse, a column of SQL Server called `c]d`, and a script whose comment ends with a carriage return.

**Expected.** Every column is found with its own default.

**Why it exists.** `]]` stands for one bracket in a name of SQL Server and for the end of two lists everywhere else.

**Checked by.** `app/ddl.blood`
