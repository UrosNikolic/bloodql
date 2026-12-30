# CONN-38 The settings of the system's own OpenSSL do not reach the one in the app

**Steps.** Start the app with `OPENSSL_CONF` naming a file that turns on a single module, one the app does not have. Connect to PostgreSQL, MySQL, ClickHouse and SQL Server, with encryption and without. Let the app look for a new version.

**Expected.** The app opens and stays open. Every connection works, and certificates are checked as always.

**Why it exists.** On somebody's openSUSE Leap 16 the app ended right after it started, and stayed open without the settings of the system's OpenSSL (#175). Settings that turn on only what the app does not have leave it without any cipher, and end it the same way. A fresh Leap 16 has no such settings.

**Checked by.** `python3 -B tools/private.py trust`, which runs every test of certificates beside such settings.
