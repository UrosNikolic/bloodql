# CARET-02 The start of the lines comes back when there is room

**Steps.** Type one long line that goes past the right edge, then format it. Do it again and go to a short line above with the arrow keys.

**Expected.** Both times the lines are seen from their first letter. In a long line the caret stays on screen while it moves.

**Why it exists.** After formatting, the first letters of every line were cut off.

**Checked by.** `lines_come_back` in `tools/measure.py`, and the arrow keys by hand
