# MARIA-17 The past of a table is one press away, whatever its columns are called

**Steps.** Make a table that keeps its history, one whose columns with the times have names of their own, and one that hides them. Change a row in each. Right-click the table and choose See its history. Do the same with a table of SQL Server that has `system_versioning`.

**Expected.** A query opens and runs, and every version of the rows is there, the newest first, with both times. No other page flashes on the way, and what was open on the Data screen stays as it was. A second one below it shows the table as it was a day ago and runs as it is.

**Why it exists.** The times are only called `row_start` and `row_end` when nobody gave them a name.

**Checked by.** `app/mariadb_tests.blood`, against the servers of the lab, and `tools/measure.py` in the window.
