# BACKUP-23 A backup of SQL Server that cannot work

**Steps.** Restore a file that is not there, one that is no backup, and one as a user without the right to. Back up as that user

**Expected.** The words of the server that say why, and not the ones that only say it ended. No database and no file is left

**Checked by.** `tools/bak.py ms22`
