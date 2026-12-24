# SSH-06 The window asks what ssh asks

**Steps.** Open a connection behind a locked key in the window. Take longer than the usual ten seconds, type a wrong phrase, then the right one. Open one behind a new server and read its fingerprint.

**Expected.** A sheet names the server and has the keyboard. The phrase shows as dots, a wrong one is said to be wrong, and the tables open after the right one. A new server is only trusted after a click.

**Checked by.** `tools/measure.py`
