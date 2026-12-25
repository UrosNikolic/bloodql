# NET-05 A locked client key opens with its passphrase

**Steps.** Connect to PostgreSQL and MySQL with a client key that is locked, with the right passphrase, a wrong one, none, and with a file that is not there.

**Expected.** Only the right one connects. The others say what is missing and where to type it.

**Why it exists.** The library answered with several lines about a bad decrypt.

**Checked by.** `app/ways_tests.blood` through `tools/private.py ways`
