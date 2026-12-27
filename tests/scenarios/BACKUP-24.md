# BACKUP-24 A backup or a restore of SQL Server that is stopped

**Steps.** Back up a database of half a gigabyte and stop it as it begins, at once, at a fifth and past the half. Restore it and stop that the same way. Then let both finish. Stop a restore once more as somebody who may make databases and does not run the server

**Expected.** It stops within moments, also in the very moment it begins. No backup file, no database and no file of one is left. When the server was done before it heard of the stop, all of it is there and it says that it finished. The same connection goes on, and what is started afterwards finishes. Somebody who does not run the server is told that the half restored database stayed, because SQL Server lets only an administrator drop it

**Why it exists.** SQL Server drops a half restored database and leaves its files on the disk at their full size, and nobody would have known. A server that hung up on the stop once made the app crash while it cleaned up. SQL Server 2025 makes an empty file again right after it was deleted, so the place is watched a moment longer.

**Checked by.** `app/sqlserver_tests.blood`
