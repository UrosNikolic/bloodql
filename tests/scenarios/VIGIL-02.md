# VIGIL-02 Watching a table for new rows in the window

**Steps.** Open a table, choose Watch for new rows, and add rows from another program. Pick a row and add more. Scroll down and add more. Choose Stop watching.

**Expected.** New rows come in on top and are lit for a moment. The picked row stays picked. While the list is scrolled nothing moves. After stopping nothing comes by itself.

**Checked by.** `tools/measure.py`, server_care
