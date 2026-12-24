# CONN-06 A server that never answers

**Steps.** Connect to an address that takes the connection and then says nothing.

**Expected.** The app gives up after ten seconds, unless the connection link names another `connect_timeout`.

**Checked by.** `tools/hangup.py`, called by `tools/measure.py`
