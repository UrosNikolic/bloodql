# CONN-05 A server hangs up in the middle of the greeting

**Steps.** Put a proxy before PostgreSQL that passes on only so many bytes of what the server answers, then hangs up, softly or hard. Try to connect with 150 such lengths.

**Expected.** The app goes on, and says that the connection was lost. It never says that the password is wrong or that a transaction is open.

**Why it exists.** The PostgreSQL library compares the name of a root certificate that is not there, when a connection ends at the wrong moment. That ended the whole app. BloodQL now always gives it a name, which is empty.

**Checked by.** `tools/hangup.py`, called by `tools/measure.py`
