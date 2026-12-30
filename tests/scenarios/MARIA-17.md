# MARIA-17 The past of a table is one press away, whatever its columns are called

**Steps.** Make a table that keeps its history, one whose columns with the times have names of their own, and one that hides them. Change a row in each. Right-click the table and choose See its history. Do the same with a table of SQL Server that has `system_versioning`.

**Expected.** A query opens with every version of the rows, the newest first, with both times. A second one below it shows the table as it was a day ago. Both run as they are.

**Why it exists.** The times are only called `row_start` and `row_end` when nobody gave them a name.

**Checked by.** `app/mariadb_tests.blood`, against the servers of the lab.
