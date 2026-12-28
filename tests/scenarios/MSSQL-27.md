# MSSQL-27 Rows of a query lead back to their table on SQL Server

**Steps.** Run queries over one table, a join, a `with`, a view, a synonym, a table in another database, a count, and one with a value to fill in. Move a column at once. Edit a row and save it. Go to another database with `use` that has a table of the same name, and run the query again.

**Expected.** Rows of one table with its key can be edited, and the change goes to the column it came from, whatever the query calls it. For the others the reason is said. After `use` nothing can be saved to the table of the same name in the first database.

**Why it exists.** SQL Server does not say with the rows where they come from, so no answer could be edited. It is asked about the statement afterwards, which does not run it again.

**Checked by.** `app/sqlserver_tests.blood`
