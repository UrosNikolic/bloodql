# RENEW-11 A list that is not ours is ignored

**Steps.** Sign the list with another key, then change one word of a list that was signed.

**Expected.** Nothing is fetched, shown or changed.

**Why it exists.** Whoever takes over the server must not be able to send anything to anybody.

**Checked by.** `tools/updates.py`
