# MSSQL-28 Every set of rows a statement gives is kept

**Steps.** Run a batch with two queries and no semicolon, a procedure that gives two sets, one whose first set has more rows than are fetched, one that fails after its first set, and a loop that gives 1,200 sets.

**Expected.** Each set is an answer of its own, named after its first column. The first set stays when the second fails. Of the loop the first 999 and the last one are kept, and the messages say so. An agent gets every set as well.

**Why it exists.** Only the last set was shown, and nothing said that there had been others.

**Checked by.** `app/sqlserver_tests.blood`
