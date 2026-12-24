# GUARD-11 Its name has to be typed

**Steps.** On a paranoid connection copy two rows with part of the name typed, then with all of it. Show personal data and copy again.

**Expected.** Part of the name does nothing. What is hidden is dots in the clipboard too. Once it is shown the real values are copied, and both are in the log.

**Checked by.** `tools/measure.py`
