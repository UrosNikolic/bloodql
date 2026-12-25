# CARE-01 Every action says what it does, what it locks, and what came of it

**Steps.** Read the list of actions for each engine, for one table and for the whole database. Give the answers a server sends back, good and bad.

**Expected.** Each action has words about what it does and who has to wait. MySQL and SQLite answer with rows, and a bad row is told as a failure.

**Checked by.** app/care.blood
