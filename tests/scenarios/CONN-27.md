# CONN-27 A certificate says whom it is from and warns before it ends

**Steps.** Test a connection with encryption. Open a connection whose client certificate ends in 13 days, tomorrow, and yesterday.

**Expected.** The test names who signed the certificate of the server and when it ends. Opening says when the client certificate ends, from two weeks before.

**Checked by.** `app/reach.blood`
