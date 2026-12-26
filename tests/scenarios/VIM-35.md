# VIM-35 u and Ctrl r in a table

**Steps.** With Vim keys on, delete three rows with 3dd, press u and then Ctrl r.

**Expected.** One u brings all three back, and Ctrl r deletes them again.

**Checked by.** `tools/measure.py`, back_elsewhere
