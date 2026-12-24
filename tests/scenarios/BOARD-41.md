# BOARD-41 a board stays in order when it goes full screen

**Steps.** Open a board with numbers, bars, tables and lines that is longer than the window. Press Full screen, scroll, and press Escape. Change the size of the window as well.

**Expected.** Every tile is about as tall as before, and nothing in it crosses its frame. A longer board scrolls. Names under and beside bars never lie on each other. On a Mac no grey band shows at the top.

**Checked by.** `app/board_tests.blood`, for every kind of chart at many sizes. The band on a Mac has to be looked at.
