# QUIT-01 quitting with connections at work

**Steps.** End a program 600 times while two dozen of its threads are still using the encryption library.

**Expected.** It never crashes.

**Why it exists.** The library cleaned up under threads that were still at work. About one end in twenty crashed.

**Checked by.** `tools/regression.py`
