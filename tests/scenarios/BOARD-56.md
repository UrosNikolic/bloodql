# BOARD-56 Days are drawn in their order

**Steps.** Draw a number, a line, an area and bars from days that come in any order, as a `group by` without an `order by` gives them.

**Expected.** Each looks the same as with the days in order. The number is that of the newest day. Bars with `sideways yes` keep the order of the rows, since they can be a ranking.

**Why it exists.** A line went back and forth across the tile, and a number showed whichever day came last. The board printed in our own help was written that way.

**Checked by.** `app/board_tests.blood`, and `tools/measure.py`, printed_examples
