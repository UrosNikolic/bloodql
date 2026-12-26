# ROWS-10 Leaving while a cell is open

**Steps.** Run a query on one table and go back to the rows of another. Type into a cell and press Ctrl 2 without Return. Press Tab and Return there. Go back and look at the review. Then type a word into a whole number and press Ctrl 2.

**Expected.** What was typed is an edit of the row it was typed in. Nothing in the answer changes. A value that cannot be right keeps you in its cell and says why, and Escape lets you go.

**Why it exists.** The open cell came along to the other screen. Tab ended the app, and Return would have put the word into another table.

**Checked by.** `tools/measure.py`
