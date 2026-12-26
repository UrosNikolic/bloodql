# EXPLAIN-18 A plan in a small window

**Steps.** Make the window 1000 by 640 and measure a query with several steps. Click a step, and click it again.

**Expected.** All steps are there first, with the slowest one marked. A click opens the explanation of a step below it, and another one closes it.

**Why it exists.** The first step was open from the start, and its explanation pushed all the others out of the window.

**Checked by.** `tools/measure.py`, back_where
