# KEYS-02 Without the mouse

**Steps.** Start the app with a saved database. Press Tab until it has the focus and Enter. Go through the list of tables with the arrows, End and Home, also past the columns under the open table. Open a table, type into a cell, press Enter, Ctrl S and Ctrl Enter.

**Expected.** The focus is always visible. The list scrolls along with it. Down goes from the last column of a table to the next table, and Home and End to the ends of the whole list. The edit is in the database.

**Why it exists.** L8 and APP-07 of the plan ask for everything by keyboard alone.

**Checked by.** `tools/measure.py`
