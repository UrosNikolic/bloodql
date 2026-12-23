# CONN-04 The app asks for a missing password

**Steps.** Open a saved connection on a computer without a keyring, and type the password when asked.

**Expected.** The server's reason and a password field show, and the tables follow. The password is remembered until the app closes, so changing the connection does not ask again.

**Checked by.** `bin/measure`
