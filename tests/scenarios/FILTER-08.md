# FILTER-08 conditions are chosen in the window

**Steps.** Press the button in the filter of a table with 305 columns. Open the columns, type a part of a name, press Enter, type a value and press Enter. Add a second condition and take the first away.

**Expected.** Typing narrows the columns. Enter shows the rows. Taking a condition away changes the rows at once, and the filter shows the SQL all along.

**Checked by.** `tools/measure.py`, choosing_filters
