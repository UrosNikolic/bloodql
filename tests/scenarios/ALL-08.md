# ALL-08 A row that somebody else just changed

**Steps.** Edit a row, let another session change it, and save. Save again. Then edit a row, let another session delete it, and save.

**Expected.** The save stops. The review shows their value under Now and the typed one beside it, and nothing was saved. Saving again writes over theirs. A deleted row is named as deleted.

**Checked by.** `save_conflict` in `tools/measure.py`
