# BACKUP-22 SQL Server there and back

**Steps.** Back up a database that has a second data file, a second log and a name with odd signs. Look at the list of backups, and bring one back into a new database. Do it again with the name that is taken, with no name at all, and after the restored database was renamed so that its files are still there. Back up from a connection that never changes anything

**Expected.**

- What comes back is the same, row for row.
- It is the first in the list, with its size.
- A name that is taken is refused, for the file as well as for the database, and nothing that is there is ever written over.
- Without a name it finds a free one, and files of a renamed database are no hindrance.

**Checked by.** `tools/bak.py ms22`, and the same with `ms19` and `ms25`
