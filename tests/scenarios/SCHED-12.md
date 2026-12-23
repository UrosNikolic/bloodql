# SCHED-12 A run is due once, and late after sleep

**Steps.** Ask whether a run is due at its time, twice at its time, after sleep, after three days off, and for no reason.

**Expected.** It runs once for each time. Three days off are one late run.

**Why it exists.** The system may start it twice or at login.

**Checked by.** `app/timers.blood` and `tools/schedules.py`
