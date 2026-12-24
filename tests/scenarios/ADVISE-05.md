# ADVISE-05 A fix is tried and leaves nothing behind

**Steps.** On PostgreSQL, try the index that a finding suggests. Do the same with a fix that is wrong and with a statement that is wrong. After each, let another connection change the same table with a lock timeout of one second, and count the indexes.

**Expected.** The first trial gives a plan that is at least five times faster. The other two fail. After every one no transaction is open, the other connection never waits, and there is no index. MySQL, ClickHouse and SQLite are never asked to try anything, because they cannot take it back.

**Why it exists.** The first version sent the rollback as a request of its own. The session refused it while a transaction was open, so the trial kept its lock on the table until BloodQL was closed.

**Checked by.** `app/findings_tests.blood`
