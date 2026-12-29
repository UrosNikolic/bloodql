# CONN-37 A list opens in front of the window it belongs to

**Steps.** Edit a connection, click its colour and click Green in the list. Open the list again and press Escape. Save.

By hand, do the same with every other window that has a list, among them a new table with its types, an import, a copy, a backup and the list of all connections.

**Expected.** The list lies in front of the window, and what is clicked is chosen. Escape closes the list alone. The colour is in the file. The field can be reached with Tab and says its colour to a screen reader.

**Why it exists.** The colours opened behind the form, and only the last one looked out below it (#164).

**Checked by.** `tools/measure.py`
