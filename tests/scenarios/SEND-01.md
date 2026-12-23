# SEND-01 A webhook gets the rows as JSON

**Steps.** Run a schedule that calls a webhook, and one whose server is busy the first time.

**Expected.** The rows arrive once. The busy server is asked again.

**Why it exists.** A result has to arrive, and only once.

**Checked by.** `tools/sending.py`
