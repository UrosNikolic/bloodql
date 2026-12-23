# BOARD-07 A board with every chart draws in a few milliseconds

**Steps.** Draw every chart five times and add up the fastest of each.

**Expected.** Below 140 ms for all twenty, reading the board text again each time. It took 34 ms on 23 December 2026.

**Why it exists.** A board that draws slowly makes the window stutter.

**Checked by.** `app/board_speed_tests.blood`, after all other tests have ended
