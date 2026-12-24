# BACKUP-19 Replacing the open database

**Steps.** Back up a SQLite file, change it, and restore over it.

**Expected.** A second press is needed. The table on screen then shows the old rows, and the file that was replaced is kept.

**Why it exists.** The table once went on showing the rows from before the restore.

**Checked by.** `tools/measure.py`
