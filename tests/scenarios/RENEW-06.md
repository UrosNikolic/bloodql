# RENEW-06 What the update check sends

**Steps.** Look at what the app sends when it asks for news, the first time, again on the same day, a day later and a month later. Do the same with updates turned off, also by hand.

**Expected.** The version, the system and the word for the first check, which is ever, day or month, and no word on the same day. Nothing about the person, the computer or the databases. Turned off, a look by hand sends the version and the system only.

**Why it exists.** The help promises this.

**Checked by.** `tools/updates.py`
