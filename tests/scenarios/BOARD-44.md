# BOARD-44 switching the connection switches the boards

**Steps.** Have two connections with a board each and an older board without a connection. Open one board and switch to the other connection, then back.

**Expected.** The list shows only the boards of the open connection, and one of them opens. Nothing of the other connection stays on screen. On the way back, the board from before is open again, at the same height.

**Why it exists.** The boards of the last connection stayed and showed errors about tables that do not exist.

**Checked by.** `tools/measure.py`
