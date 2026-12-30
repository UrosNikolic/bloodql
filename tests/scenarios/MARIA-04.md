# MARIA-04 Plans become steps with their rows and times, and the advice can be followed

**Steps.** Explain nine statements with joins, inner queries, sorting, grouping and unions, with and without running them.

**Expected.** Each plan is a tree with the rows and the times of every step. The advice only names what this version of MariaDB has.

**Why it exists.** MariaDB has no `explain analyze` and no tree of its own. Its JSON has another shape than that of MySQL.

**Checked by.** `app/mariadb_tests.blood`, against the servers of the lab.
