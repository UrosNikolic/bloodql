# BOARD-51 SQL over several lines needs no braces

**Steps.** Write `sql select day, sum(total)` in a chart, with `from orders` and `group by day` on the lines below, without braces. Do it once with a block of the board right after it, such as `from "Shop" { … }`.

**Expected.** The whole statement runs. A block of the board is never taken for SQL.

**Why it exists.** Everybody writes SQL over several lines, and the board answered "A value is missing here."

**Checked by.** `app/board.blood`
