# MARIA-19 A user with few rights is told the one line that opens each page of the server

**Steps.** Sign in to MariaDB and MySQL as a user that may only read one table. Open Users, Running now and Costliest statements. Run the line that each page shows as an administrator, and look again.

**Expected.** Each page names the right it needs itself. After that one line the page opens, and no second refusal follows.

**Why it exists.** Users and Running now once asked for a right that did not open them.

**Checked by.** `app/server_tests.blood`, against the servers of the lab.
