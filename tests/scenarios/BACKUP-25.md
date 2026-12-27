# BACKUP-25 A backup of SQL Server by a schedule

**Steps.** Let a schedule back up a database, and restore what it made. Do the same with a user who has no right to back up

**Expected.** The file is on the server with the day and the time in its name, and every row comes back. The other one fails and says in the words of the server that the right is missing

**Checked by.** `tools/bak.py ms22`
