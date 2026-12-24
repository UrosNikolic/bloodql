# SCHED-23 A schedule for backups is written and read again

**Steps.** Write a schedule that backs up a database, read it, and write a word where the number of files belongs.

**Expected.** Everything is as before, and with a number nobody can read every file stays.

**Why it exists.** A wrong number must never remove a backup.

**Checked by.** `app/schedules.blood`
