# BOARD-08 A mistake in the code leaves the last good board on screen

**Steps.** Open a board from a file on a SQLite database with twenty thousand orders. Open its code and type a bracket that is never closed.

**Expected.** Not one pixel of the board changes. The mistake is named under the code, and the file has what was typed.

**Why it exists.** Typing must never make a board disappear.

**Checked by.** `tools/measure.py`, `drawing_boards`
