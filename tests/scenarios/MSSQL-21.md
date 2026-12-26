# MSSQL-21 Rules and triggers count for rows from a file on SQL Server

**Steps.** Among 700 rows put one that breaks a check, a link, a key, a length or a type. Import it, then import it again without the rows that do not fit. Do it on a table with a trigger too.

**Expected.** The one line is named and nothing comes in. Told to leave it out, the other 700 come in. The trigger ran for each row. No waiting table stays behind.

**Why it exists.** SQL Server skips checks, links and triggers for a stream of rows unless it is told not to.

**Checked by.** `tools/sqlserver_in.py`
