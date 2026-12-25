# TRUST-04 Old and new encryption, MD5 passwords and IPv6

**Steps.** Allow a Postgres server only TLS 1.2, then only TLS 1.3, and connect. Connect as a user whose password is kept as MD5. Connect to an IPv6 address.

**Expected.** All of them connect, and the server says it is the version that was asked for.

**Checked by.** `app/trust_tests.blood` through `tools/private.py trust`
