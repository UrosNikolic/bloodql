# BOARD-37 A board from a stranger cannot break out

**Steps.** Draw boards whose SQL deletes rows, opens other files, writes files, loads code, runs programs and connects to other computers.

**Expected.** Every one is refused with a reason. All rows are still there, no file was made and nothing called out.

**Why it exists.** Boards are files that people send each other.

**Checked by.** `tools/stranger.py`
