# KEYS-01 A saved password works until it is forgotten

**Steps.** Save a password in the system keyring, connect without giving one, forget it, and connect again.

**Expected.** The first connects. The second says a password is needed.

**Why it exists.** Passwords are kept nowhere else. Checked on Linux only.

**Checked by.** `tools/private.py`
