# MSSQL-38 Somebody's open change does not hold up the lists, and it is told who holds what

**Steps.** In one session begin a transaction, make a table and add a column to another, and leave it open. In a second session read the list of tables, a table that nobody touches, the sizes, the diagram and the running queries. In a third one count the rows of the table that is being changed. Then end the first session from the list of running queries.

**Expected.**

- Every list is there within about a second. Tables stand in it without a number of rows as long as the change is open, and the diagram knows that the defaults are missing.
- The running queries show the first session as idle in transaction, with the tables it holds, since when, and its last statement. The third one waits for it by name.
- Once the first session is ended the third one gets its answer, and the lists have their numbers again.
- A schema whose defaults are missing is not kept as an earlier version, and is not compared.
- How the user's own statements wait and read stays as it was.

**Why it exists.** One forgotten migration kept the list of tables empty for as long as it was open, and the running queries said that nothing runs.

**Checked by.** `app/sqlserver_tests.blood`
