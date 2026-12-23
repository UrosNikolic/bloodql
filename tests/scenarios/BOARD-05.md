# BOARD-05 Every chart draws at every size, and nothing leaves its tile

**Steps.** Draw every chart at five sizes from 40 by 30 to 1150 by 420, without rows, and with one row.

**Expected.** No chart reports a problem. On tiles from 560 wide, no text and no box is outside the tile.

**Why it exists.** Charts break at the sizes and rows nobody tried.

**Checked by.** `app/board_tests.blood`
