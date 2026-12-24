# PASTE-06 One value for many cells

**Steps.** Select cells in several rows and type, then press Return. Do it again and press Escape. Set several to null.

**Expected.** Return sets every selected cell, Escape none. A column that does not take the value is named and nothing changes. Undo takes all of it back.

**Checked by.** `tools/measure.py`
