# PASTE-03 A pasted block shows how its columns map before anything changes

**Steps.** Copy rows with names on top, in another order than the table, and paste them. Leave a column out, send one somewhere else, and switch between new rows and rows that are there.

**Expected.** A sheet lists every column with its first values and where it goes. Names find their columns also when they are written a little differently. Nothing has changed until Paste, and Cancel changes nothing.

**Checked by.** `tools/measure.py`
