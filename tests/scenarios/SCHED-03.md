# SCHED-03 The system is told the same times

**Steps.** Turn cron lines into the form systemd reads.

**Expected.** Both mean the same, also when either a day or a weekday will do.

**Why it exists.** The system starts the runs, not the app.

**Checked by.** `app/when.blood`
