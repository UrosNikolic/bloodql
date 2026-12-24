# BACKUP-09 Over a database that is there

**Steps.** Delete and change rows, add a table, then bring the backup back over it.

**Expected.** The tables of the backup are as they were. The table that was added stays.

**Checked by.** `tools/backing.py`
