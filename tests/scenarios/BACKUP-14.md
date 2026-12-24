# BACKUP-14 What cannot work

**Steps.** As an agent, ask for a backup with a program that is too old, of a database that is not there, and for restores into the wrong kind of database, from a file that is not there, and into a connection set to never change.

**Expected.** Each says why, and the person is never asked.

**Checked by.** `tools/backing.py`
