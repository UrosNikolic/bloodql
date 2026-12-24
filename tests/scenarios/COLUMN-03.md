# COLUMN-03 Columns can stay in place while the rest scrolls

**Steps.** Right click a header and keep the columns up to there in place. Scroll sideways, click values on both sides of the line, and walk with the arrow keys from one side to the other. Make the window small.

**Expected.** The first columns never move and a line shows where they end. A click always chooses the value under the pointer, and the chosen column is never covered. When they would take more than three quarters of the table, only as many stay as fit.

**Checked by.** `app/scroll.blood`, `tools/measure.py`
