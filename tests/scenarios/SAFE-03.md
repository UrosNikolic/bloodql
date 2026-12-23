# SAFE-03 Read only on MySQL

**Steps.** Try 32 ways to write through a read only connection, among them hidden comments, procedures that end the transaction, server settings and writing and reading files on the server.

**Expected.** Every one is refused, and the data is the same afterwards.

**Checked by.** `app/mysql_tests.blood`
