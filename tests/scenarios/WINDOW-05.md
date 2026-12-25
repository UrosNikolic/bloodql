# WINDOW-05 Closing one and quitting all

**Steps.** Close one of three windows, then the first one. Press Ctrl Q with others open, once with an open transaction in another window and once with an export going on.

**Expected.** Closing takes only that window. Quitting closes all of them, and a window that has something to ask asks it, while the others stay until it is answered.

**Checked by.** `app/windows_tests.blood`, `tools/measure.py`
