# TRUST-02 A bad certificate is refused by MySQL

**Steps.** Do the same as in TRUST-01 with MySQL, whose certificate expires while the server is running.

**Expected.** The same as in TRUST-01, in the same words.

**Checked by.** `app/trust_tests.blood` through `tools/private.py trust`
