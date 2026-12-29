# TRINO-02 A password and a token sign in, and the line has to be encrypted for that

**Steps.** Connect to Trino over HTTPS with the right password, a wrong one and none. Do the same with a token. Connect to a server without passwords.

**Expected.** The right password and the right token get in under their own name. A wrong one is refused in plain words. Without one the app says where to type it.

**Why it exists.** Trino takes a password or a token only over an encrypted line.

**Checked by.** `app/trino_tests.blood`, against the server `tr484` of the lab.
