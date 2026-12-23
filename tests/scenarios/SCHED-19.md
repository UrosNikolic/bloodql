# SCHED-19 A schedule follows its query

**Steps.** Rename a query that runs on a schedule, then delete it.

**Expected.** The schedule runs the new name, and it ends with the query.

**Why it exists.** A schedule of something that is gone would fail every day.

**Checked by.** `scheduling` in `tools/measure.py`
