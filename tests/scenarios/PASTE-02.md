# PASTE-02 One value is pasted into the selected cells

**Steps.** Copy one value. Select a cell and press Ctrl V. Select several cells and press Ctrl V again.

**Expected.** The cells have the value and wait for review. The message says how many changed, and Undo takes all of them back at once. A column that cannot hold the value refuses it, with the reason.

**Checked by.** `tools/measure.py`
