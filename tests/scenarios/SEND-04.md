# SEND-04 A wrong password is named and nothing is sent

**Steps.** Sign in to the mail server as someone else.

**Expected.** The run fails with the server's words. The password is not in them.

**Why it exists.** A schedule never fails silently.

**Checked by.** `tools/sending.py`
