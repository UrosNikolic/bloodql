# MARIA-15 No word that a server keeps for itself is written without quotes

**Steps.** Ask five versions of MariaDB and three of MySQL for their words. Make a table with a column of each name that we would write without quotes.

**Expected.** Every table can be made.

**Why it exists.** MariaDB keeps words such as `portion` and `vector` for itself that MySQL does not.

**Checked by.** `app/mariadb_tests.blood`, against the servers of the lab.
