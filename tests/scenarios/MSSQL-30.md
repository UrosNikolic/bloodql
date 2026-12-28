# MSSQL-30 GO with a number runs its batch that many times

**Steps.** In the editor run batches that end with `GO 3`, `go 2`, `GO 0` and `GO` with a comment behind it, and one with a number that is far too large. Import a file in UTF-16 that ends a batch with `GO 1500`.

**Expected.** Each batch runs as often as it says, statement by statement in order. In a text, or beside other words, `GO 2` is nothing special. More than 10,000 statements are refused in the editor with a word about importing the file, which has no limit.

**Why it exists.** Scripts for SQL Server fill tables this way. The line was sent to the server, which did not know it.

**Checked by.** `app/editor.blood`, `app/sqlserver_tests.blood`
