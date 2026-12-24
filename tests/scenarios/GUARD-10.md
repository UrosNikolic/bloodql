# GUARD-10 Asked once

**Steps.** On a careful connection copy two rows, hold Enter, then click Copy. Copy again.

**Expected.** Holding Enter copies nothing. After the click the rows are in the clipboard, and it does not ask again until the database is left.

**Why it exists.** A key that is held or pressed twice must not answer a question that nobody has read.

**Checked by.** `tools/measure.py`
