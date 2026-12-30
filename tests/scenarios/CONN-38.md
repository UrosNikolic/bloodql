# CONN-38 The settings of the system's own OpenSSL do not reach the one in the app

**Steps.** Start the app with `OPENSSL_CONF` naming a file that turns on a single module, one the app does not have. Connect to PostgreSQL, MySQL, ClickHouse and SQL Server, with encryption and without. Let the app look for a new version.

**Expected.** The app opens and stays open. Every connection works, and certificates are checked as always.

**Why it exists.** On openSUSE Leap 16 the app ended right after it started (#175). The settings there are written for the system's own OpenSSL, and left the one in the app without any cipher.

**Checked by.** `python3 -B tools/private.py trust`, which runs every test of certificates beside such settings.
