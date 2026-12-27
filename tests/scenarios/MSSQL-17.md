# MSSQL-17 The lists always come while others make and drop tables

**Steps.** Read the list of tables, one table, the diagram and the sizes over and over while six other sessions make, change and drop tables.

**Expected.** Every list comes, most of them in a few hundredths of a second and none after more than about a second. A change is never sent twice.

**Why it exists.** SQL Server picks one of two sessions that wait for each other and ends it with error 1205, and that could be the one that only reads. A read that waits for nobody can come across a table that is gone before it is done, which is error 601 or 2706. And after many new tables the server thought about each list for seconds, as if it had never seen the question.

**Checked by.** `tools/sqlserver_in.py`
