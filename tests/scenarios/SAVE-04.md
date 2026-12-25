# SAVE-04 What could not be saved is kept, tried again and asked about

**Steps.** Type in a query and in a board while their folder cannot be written, or the disk is full. Switch to another tab, close the tab, open another board, rename it, quit. Then make room.

**Expected.** It says once what could not be saved and where. The text stays when something else is opened, and comes back with it. Every three seconds it is tried again, and it says so when everything is saved. Quit asks once before the text is lost.

**Why it exists.** Opening another query after a failed save threw the text away, and nothing tried again.

**Checked by.** `app/owing_tests.blood`, `tools/measure.py`
