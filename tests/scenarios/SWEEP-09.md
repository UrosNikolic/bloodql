# SWEEP-09 A value is looked for from its cell

**Steps.** Right-click on a value in a table and choose Find in every table. Press Return.

**Expected.** The search is open with that value, and it looks for the whole value. It starts with Return, since reading every table can take a while. Hidden values, empty ones and long texts do not have the line.

**Checked by.** `from_cell_and_mistakes` in `tools/measure.py`
