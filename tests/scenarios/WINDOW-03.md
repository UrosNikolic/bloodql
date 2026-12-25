# WINDOW-03 A tab becomes a window

**Steps.** Take a tab with a running query and pull it down out of its strip. Let go near the strip, far from it, and press Escape or leave the window meanwhile. Do the same with a tab that has an open transaction, and from the menu of the tab.

**Expected.** Its name follows the pointer and says where it goes. Close to the strip it stays. Otherwise it gets a window of its own with its text, its rows and its connection, and what runs in it goes on.

**Checked by.** `app/windows_tests.blood`, `tools/measure.py`
