# LINK-08 A link to a file on another computer

**Steps.** Paste ssh://ana@server.example.com:2222/var/lib/shop.db, one with ~ for the home folder there, and links without a path.

**Expected.** It becomes a SQLite connection over SSH, read only at first like any other server, and gives the same link back. A password in the link is not kept. Links without a path are refused.

**Checked by.** `app/connection.blood`
