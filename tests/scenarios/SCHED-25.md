# SCHED-25 Backups run by themselves and the last few stay

**Steps.** Schedule a backup that keeps two, run it four times with another file of somebody else in the folder, then once with the server gone.

**Expected.** The two newest stay and so does the foreign file. The run that fails removes nothing and says why.

**Checked by.** `tools/schedules.py`
