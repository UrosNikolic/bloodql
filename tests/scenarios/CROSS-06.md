# CROSS-06 Many rows between any two databases

**Steps.** Copy 250,000 rows for each of the sixteen pairs. `python3 tools/crossing.py --large 3000000` does it with more.

**Expected.** The counts and sums are equal, and the memory does not grow with the number of rows.

**Checked by.** `tools/crossing.py`
