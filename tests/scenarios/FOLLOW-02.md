# FOLLOW-02 A followed link never shows more than its row

**Steps.** On D1 or Convex open two tables, so that their columns are known. Follow a link from one to the other, press the arrow back, and pick a table from Find in every table.

**Expected.** The other table shows only the row the link leads to. Back shows the same filter, order and rows as before. A table picked from the list shows only the rows with the value.

**Why it exists.** With the columns known the rows were asked for before the filter was set, so the filter stood there and every row showed.

**Checked by.** `app/follow_tests.blood`
