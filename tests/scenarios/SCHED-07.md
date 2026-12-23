# SCHED-07 A result is saved exactly

**Steps.** Run a schedule with a long id, quotes, null and an empty text, as CSV and as JSON.

**Expected.** Every value is as the database wrote it.

**Why it exists.** Long ids lose digits when they are read as numbers.

**Checked by.** `tools/schedules.py`
