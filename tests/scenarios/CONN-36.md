# CONN-36 A table goes to the usual schema when nobody names one

**Steps.** Open a server with several schemas, among them one whose name comes first in the alphabet. Import a file into a new table, copy a table there, make a new table and compare schemas, without choosing a schema.

**Expected.** It is public on PostgreSQL, dbo on SQL Server, the chosen database on MySQL and ClickHouse, and the schema of the connection on Trino. Only when that one is not there is it the first.

**Why it exists.** On Trino the first schema of the alphabet was taken.

**Checked by.** `app/connection.blood`.
