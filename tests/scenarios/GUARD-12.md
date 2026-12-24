# GUARD-12 A window that locks itself

**Steps.** Leave a connection alone for as long as it says. Type a wrong password, then the right one.

**Expected.** Nothing of the database is drawn while it is locked. Only the password of the account opens it. Personal data is hidden again after that.

**Checked by.** `tools/measure.py`
