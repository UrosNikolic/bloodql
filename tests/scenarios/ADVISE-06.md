# ADVISE-06 Every advice makes the statement faster on MariaDB

**Steps.** Run slow statements on MariaDB 10.6, 11.8 and 13.1. Follow each advice, and run them again.

**Expected.** Each one is faster afterwards, and the advice says by how much. An index that does not help is taken away again.

**Why it exists.** MariaDB has no index over an expression and joins without a hash by default, so other advice helps than on MySQL.

**Checked by.** `app/findings_tests.blood`, against the servers of the lab.
