# TRINO-25 A client certificate signs in to Trino

**Steps.** Connect with a client certificate whose key has a passphrase, with its own name as the user, with none, with a wrong passphrase and with the name of somebody else.

**Expected.** Trino knows the person by the name in the certificate. A wrong passphrase is told before anything is sent. Another name is refused by the server, in its own words.

**Checked by.** `app/browser_tests.blood` through `tools/private.py browser`.
