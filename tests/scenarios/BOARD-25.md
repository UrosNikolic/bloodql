# BOARD-25 Answers of two databases become one table

**Steps.** Join days that two databases write differently, with days that only one of them has. Join single values, and one that is missing.

**Expected.** Rows with the same day become one, in order, with gaps where a side has nothing.

**Why it exists.** Orders are in one database and visits in another.

**Checked by.** `app/metrics.blood`
