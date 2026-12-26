# VIM-34 Keys in a table without rows

**Steps.** Open an empty table. Press every key of the table, first with Vim keys on and then off, such as `dd`, `yy`, `vjd`, `9G`, Delete, F2 and Ctrl D.

**Expected.** Nothing happens where there is no row, and the app goes on.

**Why it exists.** The random tester pressed `dd` in an empty table, and the app ended.

**Checked by.** `tools/measure.py`, without_rows
