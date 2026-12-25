# CONN-26 A failed test names the step, the cause and one thing to try

**Steps.** Test connections that fail at the name, the port, a firewall, encryption, the certificate, the key, the password, the database, and the SQL after connecting.

**Expected.** Every step before it has a check, the one that failed has a cross, and the ones after it are pale. One sentence says what to try.

**Checked by.** `app/reach.blood`
