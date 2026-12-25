# PANEL-02 Every connection looks the way you left it

**Steps.** With one connection hide the sidebar, open a row, and move the edges. Go to another connection, arrange it differently, and come back. Start the app again. Delete a connection.

**Expected.** Widths, the split of the query page, the sidebar and the row panel come back for each connection. A new one starts with what is on screen. A deleted one leaves nothing behind.

**Checked by.** `app/panels.blood`, `tools/measure.py`
