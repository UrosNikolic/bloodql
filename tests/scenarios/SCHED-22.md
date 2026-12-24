# SCHED-22 Earlier runs

**Steps.** Run a schedule a few times, once with a mistake in its SQL. Press Earlier runs, then Back.

**Expected.** The newest stands first, each with its time, rows, how long it took and what became of it. The one that failed says why.

**Checked by.** `tools/measure.py`
