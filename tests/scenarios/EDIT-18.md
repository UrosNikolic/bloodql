# EDIT-18 F2 edits a value

**Steps.** Mark a cell with the arrow keys and press F2. Change it and press Return. Do it on a long text, on a cell that cannot be changed, in an answer of a query, and with Vim keys on.

**Expected.** F2 does the same as Return. The value opens with the caret at its end, and a cell that cannot be changed says why.

**Why it exists.** Everybody who comes from a spreadsheet presses F2, and it did nothing.

**Checked by.** `tools/measure.py`
