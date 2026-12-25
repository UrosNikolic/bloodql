# TRUST-01 A bad certificate is refused by Postgres

**Steps.** Give a Postgres server a certificate that has expired, one that is self-signed, one for another name and one from an unknown issuer. Connect with the full check, with the check of the issuer only, and with encryption but no check.

**Expected.** The full check refuses all four, each with its own reason in plain words. The check of the issuer lets only the wrong name through. Without a check all four connect.

**Checked by.** `app/trust_tests.blood` through `tools/private.py trust`
