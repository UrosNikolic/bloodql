# PASTE-08 Undo never takes back more than it says

**Steps.** Change many cells at once, edit another cell, then press Undo in the message.

**Expected.** The message says that the edits have changed since, and nothing is lost.

**Checked by.** `tools/measure.py`
