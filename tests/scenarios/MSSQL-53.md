# MSSQL-53 Rows in any order arrive in SQL Server as they are in the file

**Steps.** Import 230,000 rows that are in order, backwards, mixed, with two swapped in the middle and where a batch ends, with the smallest one last, and with one twice. Do it for tables ordered by one key, a key going down, two keys, numbers of other sizes, nothing, and a column whose values repeat.

**Expected.** Every row is there with its values. A key that is there twice stops the import, names its line, and leaves the table as it was.

**Why it exists.** Rows travel while the file is still being read, and the server is told when they come in the order of the table so it need not sort them. That has to be true for every row, also when the order ends halfway.

**Checked by.** `tools/in_order.py`
