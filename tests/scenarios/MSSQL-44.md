# MSSQL-44 A big table is asked about in small questions

**Steps.** Open Structure for a table with 120 columns and 40 indexes on SQL Server right after the server forgot all its plans, and again. Look in the plan cache what planning cost

**Expected.**

- No question of BloodQL needs more than 80 MB to be planned. SQL Server lets only one very big question through at a time, so on a busy server a bigger one waits behind everybody else's.
- All parts travel together, and arrive as one list with the sections in their usual order.
- Each part passes the check for reading on its own, so a change behind a semicolon is refused there too.
- When the server ends one part, no half list is shown.

**Why it exists.** One question of 30,000 letters took 150 MB and most of a second to plan, and waited up to five seconds when others did the same.

**Checked by.** `app/sqlserver_tests.blood`
