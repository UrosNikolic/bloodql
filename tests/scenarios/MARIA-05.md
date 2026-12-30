# MARIA-05 A change is planned where changes are allowed, and touches nothing

**Steps.** Explain an insert, an update and a delete in a connection that may change rows, and in one that may only read.

**Expected.** The first shows the plan and no row changes. The second says that a connection which only reads cannot do it.

**Why it exists.** MariaDB refuses to explain a change inside of a transaction that only reads.

**Checked by.** `app/mariadb_tests.blood`, against the servers of the lab.
