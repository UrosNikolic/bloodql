# EDIT-14 Ctrl Z goes back through the edits

**Steps.** Delete three rows at once and press Ctrl Z, Ctrl Shift Z and Ctrl Z. Change two values far apart, and press Ctrl Z twice. Save something and press Ctrl Z.

**Expected.** What was done at once is taken back at once and can be done again. Then one value goes back after the other, and the table goes to the row it happens in. When there is nothing to take back, a message says so. What is saved stays.

**Why it exists.** Ctrl Z did nothing after a row was deleted by accident, and said nothing either.

**Checked by.** `tools/measure.py`, place_kept, and `app/retrace.blood`
