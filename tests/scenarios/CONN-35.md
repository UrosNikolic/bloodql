# CONN-35 The page somebody chose stays while a database opens

**Steps.** Open a database and quit. Drop the table that was open and make it again with the same name. Open the database over a slow line, choose the table from the list that is there at once, and press Ctrl 2 before its rows come. Then press Ctrl 1.

**Expected.** Queries stays when the tables come. Back on Data the table of last time opens with its rows.

**Why it exists.** The app went back to Data by itself as soon as the tables came, and what somebody typed for the editor went to the table.

**Checked by.** `tools/measure.py`
