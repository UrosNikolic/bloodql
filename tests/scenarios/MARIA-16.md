# MARIA-16 Every type and default that the form offers works

**Steps.** Make a table for each type that is offered, with each default that somebody would choose for it, on five versions of MariaDB and three of MySQL.

**Expected.** Every table can be made.

**Why it exists.** MySQL takes a default for a long text only between brackets, and the time of now only as exact as the column.

**Checked by.** `app/making_tests.blood`, against the servers of the lab.
