# SCROLL-03 The last row ends exactly at the bottom

**Steps.** Scroll 1 million rows to the very end.

**Expected.** Row 1,000,000 is whole and touches the bottom edge. Never more than one screen of rows is drawn.

**Why it exists.** Positions lose precision in very long tables.

**Checked by.** `bin/test`
