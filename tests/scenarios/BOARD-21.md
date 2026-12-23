# BOARD-21 Moving and resizing a tile changes only the words that have to change

**Steps.** Change widths and heights that are written beside a title, in the block, or not at all. Move tiles past other tiles, past comments and past lines between them.

**Expected.** Comments go along with their tile, and everything else stays exactly as it was typed. A width that is worked out, and tiles that share a line, are left alone.

**Why it exists.** The code belongs to the person who wrote it.

**Checked by.** `app/arrange.blood`
