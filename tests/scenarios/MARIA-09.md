# MARIA-09 Backups keep sequences, packages and the rows of the past

**Steps.** Back up a database with a sequence that has counted, a package and a table with history. Restore it under another name.

**Expected.** The sequence goes on where it was, the package answers, and the old rows are there from MariaDB 10.11 on.

**Why it exists.** `mysqldump` leaves all of them out, so `mariadb-dump` has to do it.

**Checked by.** `tools/backing.py` with `BLOODQL_LAB_MY=ma131`, and once for each other server.
