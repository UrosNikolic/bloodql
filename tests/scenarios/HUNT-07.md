# HUNT-07 The list follows what was opened

**Steps.** On a database with hundreds of tables, open one from far down the list with Ctrl K, or by following a foreign key. Do it again with the heading of its schema closed, and with other words in the search over the list.

**Expected.** The list opens the heading, forgets the words that would hide the table, and scrolls just far enough that the table shows with a little room around it.

**Checked by.** `tools/measure.py`
