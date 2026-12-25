# WINDOW-10 Every window is drawn with its own text

**Steps.** Open two queries in tabs, a short one and one of several lines. Pull the long one out into a window of its own. Pull out the only tab of a window. Open one query in two windows and shorten it in one of them.

**Expected.** Every window goes on and shows the lines of its own text at once, with the right numbers and colours.

**Why it exists.** The window that stayed behind drew the short text with the lines of the long one, and the app ended.

**Checked by.** `app/windows_tests.blood`, `tools/measure.py`
