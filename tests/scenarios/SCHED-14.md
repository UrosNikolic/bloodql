# SCHED-14 Every schedule is handed to the system

**Steps.** Run `bloodql schedules` with nine schedules, let systemd check the files, pause one and run it again.

**Expected.** Nine timers, no complaint from systemd, then eight.

**Why it exists.** A schedule has to run with the app closed.

**Checked by.** `tools/schedules.py`
