# SWEEP-08 Hidden columns are not searched

**Steps.** Hide personal data and look for an address that is only in a hidden column.

**Expected.** It is not found, and the sheet does not tell that it is there.

**Why it exists.** A count alone would already give it away.

**Checked by.** `tools/measure.py`
