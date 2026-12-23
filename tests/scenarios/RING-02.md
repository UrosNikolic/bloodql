# RING-02 A password is saved even when nobody waits for it

**Steps.** Save a password and close at once, the way the window does it, twenty times.

**Expected.** It is in the keyring every time.

**Why it exists.** The window used to throw the work away before it began, and only waiting tests passed.

**Checked by.** `app/secret_tests.blood`
