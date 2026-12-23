# CONN-01 Connection problems are told apart

**Steps.** Use a wrong password, a wrong port, a missing database and an unknown host.

**Expected.** Each has its own message, and none shows the password.

**Why it exists.** The fix differs for each.

**Checked by.** `app/db_tests.blood`
