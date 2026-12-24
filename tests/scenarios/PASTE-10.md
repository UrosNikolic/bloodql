# PASTE-10 Typing after selecting everything

**Steps.** Select all rows with Ctrl A in a table that is longer than the window. Type a word and press Return.

**Expected.** The table moves to the marked cell. The whole word arrives there, and no other cell changes.

**Why it exists.** The marked cell was far below, so only the first letter of a word arrived.

**Checked by.** `tools/measure.py`
