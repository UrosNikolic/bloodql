# OTHERS-01 A services file

**Steps.** Read a `pg_service.conf` with comments, TLS and a password, and other files that look a little like one.

**Expected.** Every service is a connection with its host, port, user and certificates. Servers elsewhere are taken for production and never change anything until somebody says otherwise.

**Checked by.** `app/others_tests.blood`
