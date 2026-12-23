# ALERT-05 An alert that cannot see its number says so

**Steps.** Empty the table, let the query return a word, and rename the tile.

**Expected.** Each run fails with the reason and a notification. The number before is kept.

**Why it exists.** Silence would look as if all is well.

**Checked by.** `tools/schedules.py`
