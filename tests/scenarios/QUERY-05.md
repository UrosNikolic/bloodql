# QUERY-05 Each screen keeps its own table

**Steps.** Run a delete in Queries and cancel it, go back to Data and reload.

**Expected.** The delete waits for a yes, nothing is deleted, and the table looks as before.

**Checked by.** `bin/measure`
