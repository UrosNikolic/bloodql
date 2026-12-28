# DDL-03 A list with brackets in it

**Steps.** Read a table whose default is a list of lists on Postgres and ClickHouse, columns of SQL Server called `c]d`, `5" pipe` and `'s left`, and a script whose comment ends with a carriage return.

**Expected.** Every column is found with its own default.

**Why it exists.** `]]` stands for one bracket in a name of SQL Server and for the end of two lists everywhere else. A name that begins with a number and has a quote in it was taken for a list, and the rest of the script went with it.

**Checked by.** `app/ddl.blood`
