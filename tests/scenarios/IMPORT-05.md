# IMPORT-05 Rows that do not fit are named

**Steps.** Import a file in which one row in a hundred is wrong, first as it is and then with those rows left out.

**Expected.** The first time each bad row is listed with its line, its column, its value and the reason, and nothing came in. The second time all other rows are there.

**Checked by.** `tools/arriving.py`
