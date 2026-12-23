# BOARD-27 A board in full screen fills it

**Steps.** Stretch the tiles of a board to a taller screen, and squeeze them into one that is far too small. In the window, press Full screen, look at it, and press Escape.

**Expected.** The last row ends where the screen ends and the gaps keep their size. Nothing gets smaller than 60 percent, and from there the board scrolls. In full screen only the board is there, and Escape brings everything back.

**Why it exists.** A display on a wall has nobody to scroll it.

**Checked by.** `app/arrange.blood` and `tools/measure.py`
