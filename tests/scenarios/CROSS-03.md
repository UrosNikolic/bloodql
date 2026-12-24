# CROSS-03 There and back

**Steps.** Copy a table with odd texts, long numbers, bytes, JSON, lists and times into another database, and from there back into a table made like the first one. Do this for all sixteen pairs.

**Expected.** Every value is what it was. Only zeros at the end of a time that SQLite keeps as text may be gone.

**Checked by.** `tools/crossing.py`
