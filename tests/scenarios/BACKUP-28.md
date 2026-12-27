# BACKUP-28 Two backups with one name at the same moment

**Steps.** Back up a database on SQL Server while somebody else makes a slower backup into the same file, eight times, each a little later than the one before. Then ask for a name with `?` and `*` in it.

**Expected.** Ours is refused, and the backup of the other person is whole every time. When SQL Server ruins the file by itself, ours says that it cannot be read. The two signs are left out of the name, and no other file is gone.

**Why it exists.** The clean-up after a failed backup could delete the file of the other person, and SQL Server takes `*` and `?` for any letters when it deletes. SQL Server 2025 often ruins the file when two begin at once, also with two of its own clients (20 times out of 48), and tells the one that came first that all went well.

**Checked by.** `tools/bak.py`
