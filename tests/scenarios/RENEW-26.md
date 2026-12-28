# RENEW-26 A version is brought back

**Steps.** With a stand-in for the bucket, bring back an older version. Then try it with a changed list, with the list of another version, with a list without a signature, and with an old version whose files are not the ones GitHub built.

**Expected.** Only the first is brought back. Every other try stops with a reason and changes nothing.

**Why it exists.** Bringing back a version sends it to everybody, so it needs the same proof as a new one.

**Checked by.** `tools/updates.py`
