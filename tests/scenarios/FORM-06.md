# FORM-06 A database on this computer opens at the first try

**Steps.** Set up a connection by hand and leave the host as it is. Choose MySQL, MariaDB or PostgreSQL, fill in the user and the password, and press Test connection. Then write another host.

**Expected.** The test passes, also when the server made a certificate of its own. With another host, encryption goes to Full check. SQL Server and Convex are always strict.

**Why it exists.** MySQL 8 and MariaDB 11.4 make certificates by themselves, and the full check refused every one of them on the own computer.

**Checked by.** `app/form.blood`
