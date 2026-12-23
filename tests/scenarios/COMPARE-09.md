# COMPARE-09 A thousand tables on each side

**Steps.** Compare two Postgres databases of a thousand tables in two connections.

**Expected.** The differences show within four seconds. Measured at about two.

**Why it exists.** Asking about each table by itself took 17 seconds until the plan was kept and the counters were read directly.

**Checked by.** `tools/measure.py`
