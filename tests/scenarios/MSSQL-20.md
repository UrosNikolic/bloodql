# MSSQL-20 Rows that are in the table already on SQL Server

**Steps.** Import rows whose key is there, twice in the file, or empty. Refuse them, leave them and update them. Match by another unique column. Then insert a row by hand.

**Expected.** Refused, nothing comes in and the row is named. Left, the first of two counts. Updated, the last of two counts and columns the file has not stay. The table counts on behind the highest id of the file.

**Why it exists.** A new way to send rows, in one stream, needs its own way to tell rows apart.

**Checked by.** `tools/sqlserver_in.py`
