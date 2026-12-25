# MENU-10 Ctrl Z takes back what the Undo button would

**Steps.** Keep a guessed link and press Ctrl Z while the Undo button is there. Keep it again, open a query, type a word and press Ctrl Z.

**Expected.** The first time the link is only guessed again. In the query only the typing goes, and the link stays kept.

**Why it exists.** Undo was a button only, and everybody presses Ctrl Z.

**Checked by.** `tools/measure.py`
