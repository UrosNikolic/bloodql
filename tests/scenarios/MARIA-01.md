# MARIA-01 Signs in every way MariaDB has, with and without encryption

**Steps.** Sign in to MariaDB 10.6, 10.11, 11.4, 11.8 and 13.1 with users of `mysql_native_password`, `ed25519`, `parsec`, `caching_sha2_password` and PAM, with letters outside of ASCII in the password. Do it with encryption and without. Type a wrong password for each.

**Expected.** Every right password gets in. One that would have to go over the line in the open is only sent when the line is encrypted or stays on this computer. A wrong password is called wrong.

**Why it exists.** `parsec` and `ed25519` exist nowhere else, and MariaDB says "using password: NO" about a wrong password with some of them.

**Checked by.** `app/mariadb_tests.blood`, against the servers of the lab.
