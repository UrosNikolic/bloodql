# WRITE-03 Changing data from the editor

**Steps.** Run an update in the editor, cancel it, run it again and confirm. Run several statements where the last one fails. Try the same on a read only connection.

**Expected.** Nothing changes before Run. A failure takes back the statements before it. Read only stays read only.

**Checked by.** `tools/measure.py`
