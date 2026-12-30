# MARIA-02 The list has everything a server holds, and what an ordinary user may see

**Steps.** Open a database with tables that keep their history, periods, sequences, packages, partitions, views, triggers, events and columns nobody sees. Do it as root and as a user who may only read.

**Expected.** Every one has its own kind and stands in its own group. The user who may only read sees what the server shows them, without an error.

**Why it exists.** MariaDB calls some of these `SEQUENCE` or `SYSTEM VERSIONED`, which MySQL has no word for.

**Checked by.** `app/mariadb_tests.blood`, against the servers of the lab.
