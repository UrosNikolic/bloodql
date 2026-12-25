# OTHERS-18 A file that DBX locked

**Steps.** Export the connections in DBX with a passphrase. In BloodQL open Import from another app, type the place of the file and press Enter. Type a wrong passphrase first, then the right one, and add the connections.

**Expected.** The dialog asks for the passphrase as soon as it sees that the file is locked. A wrong one is named, and nothing is added. The right one shows the connections, and they work with their passwords, which nobody has to type again. The passwords, also the one of a proxy, are in the keyring and in no file. An agent is told that a person has to open the file.

**Checked by.** `app/gather.blood` with a file that a browser's own encryption made, and `gather_locked` in `tools/measure.py`
