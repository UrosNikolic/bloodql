# CONVEX-43 What a read-only connection cannot do has no button

**Steps.** Connect with a key that may only read. Go through Schedules, Variables, Backups and Deployment, open a waiting run, a variable and a backup. Do the same with a full key.

**Expected.** With the key that only reads there is no New variable, Change, Remove, Set a schedule, Restore, New backup, Delete, Stop, Cancel, Pause or Resume. Everything that only looks stays, such as Show, Copy, Download and Its logs. With the full key all of them are there. Should one of them be reached another way, it is refused with the reason.

**Why it exists.** The pages of the server offered buttons that could only say no, while the rows had none.

**Checked by.** `tools/convex_window.py`
