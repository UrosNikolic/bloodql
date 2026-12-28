# BACKUP-26 The list of backups holds only what is still there

**Steps.** Make a backup of SQL Server, look at the list, delete the file on the server and look again, also as a user with few rights

**Expected.** It is in the list first and gone afterwards. Backups in other places of the server stay. A server before 2017 shows all of them, because it cannot tell

**Why it exists.** The server remembers every backup it ever made, so with a backup each night the list was full of files that are long gone.

**Checked by.** `tools/bak.py ms22`
