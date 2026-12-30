# CONN-34 A password for MySQL or MariaDB is not sent where others could read it

**Steps.** With a new user of MySQL 8, one of MariaDB with `caching_sha2_password` and one of MariaDB with PAM, and encryption off, connect to a server on another computer, to the same one with encryption required, and to one on this computer.

**Expected.** The first is refused, says that the password was not sent, and offers to turn encryption on. The other two connect.

**Why it exists.** Without encryption the server sends the key that locks the password, and somebody on the way could send one of their own. PAM wants the password itself.

**Checked by.** `tools/holes.py`
