# MSSQL-25 Plans of SQL Server

**Steps.** Explain and measure a statement that reads a whole table for a few rows. Explain one with a mistake, and a delete. Measure the delete. Run a usual statement after each.

**Expected.** The plan is drawn with every step, its rows and its time. The index the server misses is offered as a statement. The mistake is told in the words of the server. A delete is only planned, and measuring it is refused while only reading. The next statement runs as always.

**Why it exists.** The connection said that plans are not available. The setting for plans belongs to the connection, so it must never stay on.

**Checked by.** `app/sqlserver_tests.blood`
