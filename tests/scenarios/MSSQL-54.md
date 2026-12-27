# MSSQL-54 A plan of SQL Server never runs the statement

**Steps.** Ask for the plan of a delete, an update and an insert, with values and without, on a connection that may change things and on one that only reads. Then ask the reading one to measure a delete, to end the planning inside of the plan, and to plan a statement that opens a file or another server.

**Expected.** Every plan comes and the table keeps its three rows. The others are refused before they reach the server.

**Why it exists.** A plan is allowed on a connection that only reads, so nothing may run through it. A statement with values travels in another way than one without.

**Checked by.** `app/sqlserver_safety_tests.blood`, on 2019, 2022 and 2025
