# PASTE-10 Typing after selecting everything

**Steps.** Select all rows with Ctrl A in a table that is longer than the window. Type a word and press Return.

**Expected.** The marked cell is in the first row, in the column where the cursor was. The whole word arrives there, and no other cell changes.

**Why it exists.** The marked cell was far below, so only the first letter of a word arrived. Later the word went into the last row, which nobody could see.

**Checked by.** `tools/measure.py`
