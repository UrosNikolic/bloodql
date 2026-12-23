# RING-01 A password saved in the keyring opens the connection

**Steps.** Save a password, connect without typing it, forget it, and connect again.

**Expected.** The first connection opens. The second one asks for a password.

**Why it exists.** Passwords are never in a file.

**Checked by.** `app/secret_tests.blood`
