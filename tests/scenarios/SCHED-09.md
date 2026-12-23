# SCHED-09 A schedule only reads

**Steps.** Run an insert from a schedule that only reads, on a connection that never allows changes, and with both allowed.

**Expected.** Only the last one adds a row, and only one.

**Why it exists.** Nobody is watching when it runs.

**Checked by.** `tools/schedules.py`
