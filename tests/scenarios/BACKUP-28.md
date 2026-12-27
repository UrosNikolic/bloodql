# BACKUP-28 Two backups with one name at the same moment

**Steps.** Back up a database on SQL Server while somebody else makes a backup with the same file name, eight times at slightly different moments. Then ask for a name with `?` and `*` in it.

**Expected.** Each time one whole backup is there and can be restored. The two signs are left out of the name, and no other file is gone.

**Why it exists.** The clean-up after a failed backup could delete the file of the other person, and SQL Server takes `*` and `?` for any letters when it deletes.

**Checked by.** `tools/bak.py`
