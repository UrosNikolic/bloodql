# BOARD-17 A board refreshes by itself and is never blank meanwhile

**Steps.** Open a board with refresh 5s and add orders from another program.

**Expected.** The new numbers show within seconds, and the tiles are never empty on the way.

**Why it exists.** A board on a wall has nobody to press refresh.

**Checked by.** `tools/measure.py`
