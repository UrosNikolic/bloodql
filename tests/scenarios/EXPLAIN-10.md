# EXPLAIN-10 A plan in the window

**Steps.** Press Ctrl Shift E in a query that joins two tables, copy the plan, then run the query.

**Expected.** The plan has the join, both tables, times and rows. Running the query shows its rows and no plan.

**Checked by.** `bin/measure`
