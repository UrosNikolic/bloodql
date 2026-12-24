# HAND-02 A lost connection

**Steps.** End the session from another one while a transaction is open, then run again.

**Expected.** The first run says that the connection was lost. Only the next one starts a new transaction.

**Checked by.** `app/hand_tests.blood`
