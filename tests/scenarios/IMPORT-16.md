# IMPORT-16 The import closes to where somebody was

**Steps.** Look at a table, search for Import from another app, open it and press Escape. Then open it from the list of connections and press Escape.

**Expected.** The first time the table is there again, with the keyboard in it. The second time the list of connections is.

**Why it exists.** It always closed to the list of connections, also for somebody who had never opened that.

**Checked by.** `tools/measure.py`, back_where and gather
