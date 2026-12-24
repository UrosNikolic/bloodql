# BACKUP-20 What never changes

**Steps.** Open a connection that is set to never change, type restore in its menu and press Enter, then back it up.

**Expected.** There is no such entry, and nothing opens. The backup is made.

**Why it exists.** Enter once opened Edit connection, whose first letter is the second one of restore.

**Checked by.** `tools/measure.py`
