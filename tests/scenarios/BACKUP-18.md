# BACKUP-18 Stopping

**Steps.** Stop a backup of 2.5 million rows, and then a restore of them.

**Expected.** The server is free at once. Neither a file nor a database is left.

**Checked by.** `tools/measure.py`
