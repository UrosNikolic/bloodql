# GATE-03 Nobody else gets in

**Steps.** Ask without the token, with another one, with the origin of a web page, for another host name, for another path, with a session that is not there, and with GET. Look at which addresses it listens on.

**Expected.** Each is refused with the right number. It listens on 127.0.0.1 only.

**Checked by.** `tools/gate.py`
