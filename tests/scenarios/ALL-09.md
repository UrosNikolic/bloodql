# ALL-09 5,000 edits of which one breaks a rule

**Steps.** Save 5,000 edits where number 4,000 is refused by the database.

**Expected.** Nothing is saved, the row is named, and it takes less than three seconds. The list of edits scrolls smoothly.

**Checked by.** `save_many` in `tools/measure.py`
