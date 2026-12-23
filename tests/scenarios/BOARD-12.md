# BOARD-12 An agent builds what no tile offers, and can change nothing

**Steps.** An agent reads the guide, draws a seat map coloured by sales, and then a board whose query deletes rows.

**Expected.** It gets a picture of the seat map. The other board says which line tried to write, and the rows are still there.

**Why it exists.** Agents must see their own work, and a board only ever reads.

**Checked by.** `tools/measure.py`
