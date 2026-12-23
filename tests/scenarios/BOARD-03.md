# BOARD-03 Numbers and times read the way people write them

**Steps.** Format money, percentages, sizes, durations and dates, below zero, before 1970 and near the next unit.

**Expected.** 999,999 becomes 1M and not 1,000K, and money has two digits behind the point or none.

**Why it exists.** A wrong number on a board is worse than no board.

**Checked by.** `app/readable.blood`
