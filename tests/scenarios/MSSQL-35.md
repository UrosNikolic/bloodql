# MSSQL-35 How much room everything takes on SQL Server, for every user

**Steps.** On 2019, 2022 and 2025. Make a schema and a table with a bracket and a quote in their names, 20,000 rows with a text of 9,000 letters each, a unique index, an ordinary one and one that is off, and an empty table beside it. Read the table through the unique index three times. Open the disk space page as an administrator and as a user who may only read that schema. Then run everything the page offers for the table and for the whole database.

**Expected.** Both see the table with its long texts, its indexes, its rows and when its statistics were updated, the empty table with nothing, and the size of this database. The administrator also sees the other databases with their sizes, how much of the disk is free and when the last full backup was. For the other user those lines are missing and nothing says there is a problem. The pieces say that the unique index was used 3 times, or say nothing about it to whoever may not know. A log over 1 GB that is larger than the data is pointed out, with what it waits for. Statistics, tidying, rebuilding and checking go through, and a check says that nothing is damaged.

**Why it exists.** The page used the counters of the server for everything, so a user without rights on the server saw only an error.

**Checked by.** `app/sqlserver_tests.blood`
