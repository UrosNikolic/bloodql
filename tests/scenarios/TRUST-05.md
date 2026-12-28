# TRUST-05 A bad certificate is refused by SQL Server

**Steps.** Do the same as in TRUST-01 with SQL Server, which is started again with each certificate because it reads one only then.

**Expected.** The same as in TRUST-01, in the same words.

**Checked by.** `app/trust_tests.blood` through `tools/private.py trust`
