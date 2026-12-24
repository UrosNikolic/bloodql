# BACKUP-21 Quitting in the middle

**Steps.** Quit twice while a restore into a new database runs, on a server that takes eight seconds to drop a database.

**Expected.** The window closes at once. The half database is taken away, even when the server needs many seconds for it.

**Why it exists.** The app waited five seconds for the server with its window still open, and then left the half database behind.

**Checked by.** `tools/measure.py`
