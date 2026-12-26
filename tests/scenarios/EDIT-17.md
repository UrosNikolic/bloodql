# EDIT-17 Ctrl Z in the result of a query

**Steps.** Run a query on one table, change a value in its result and press Ctrl Z and Ctrl Shift Z. Then type in the query and press Ctrl Z there.

**Expected.** In the result the value goes back and comes again. In the text only what was typed goes, and the edit still waits.

**Checked by.** `tools/measure.py`, back_elsewhere
