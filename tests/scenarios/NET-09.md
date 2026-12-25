# NET-09 A backup goes the same way as everything else

**Steps.** Connect to PostgreSQL through an HTTP proxy with a password and with a client key that is locked, and make a backup. Then try the same with MySQL.

**Expected.** The backup of PostgreSQL holds the tables. MySQL says that its own programs cannot open a key with a passphrase. No password is in the arguments of a program.

**Checked by.** `app/ways_tests.blood` through `tools/private.py ways`
