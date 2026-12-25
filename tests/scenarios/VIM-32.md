# VIM-32 The ends of a table with Vim keys

**Steps.** Turn Vim keys on and open a table of 100,000 rows. Press `G`, then `gg`, then `54321G`.

**Expected.** The last row of the table is selected, then the first one, then row 54,321. It is the whole table that counts, and not only the rows that were loaded.

**Checked by.** `going_through_pages` in `tools/measure.py`
