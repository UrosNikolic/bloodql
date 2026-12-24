# SCHED-26 Backups are scheduled in the window

**Steps.** Open the sheet of a backup, choose Schedule, set the time and how many stay, save it, open it again and remove it.

**Expected.** The sheet of the backup shows when it runs. What was chosen before goes along, and rows for sending are not there.

**Checked by.** `tools/measure.py`
