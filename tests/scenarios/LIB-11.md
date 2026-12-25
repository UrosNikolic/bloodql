# LIB-11 The history tells stopped from failed

**Steps.** Run a query that takes long and press Stop. Run one that goes over the time limit of the connection. Look at the history, and ask an agent for it.

**Expected.** The first says stopped, in the quiet colour. The second says failed, in red, like every query the server refused.

**Why it exists.** A query that somebody stopped on purpose stood there in red like a mistake.

**Checked by.** `app/library.blood` and `tools/measure.py`
