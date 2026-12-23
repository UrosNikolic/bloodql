# BOARD-23 Tiles are moved and resized with the mouse

**Steps.** Try to pull a tile while only looking at a board. Open the code, pull a tile wider, undo it, pull it taller, undo it, move it behind another one, and take one and press Escape.

**Expected.** Nothing changes while only looking. While editing, the file holds exactly the new width, height or order, one undo takes back a whole pull, and Escape leaves everything as it was.

**Why it exists.** The mouse and the code are two ways to do the same thing and must never disagree.

**Checked by.** `tools/measure.py`
