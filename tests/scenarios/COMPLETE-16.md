# COMPLETE-16 After for come the locks, and the past of a table where the server keeps one

**Steps.** Write `select * from prices for sys` on MariaDB and on SQL Server. Write `for u` behind a `where` on MySQL and PostgreSQL.

**Expected.** Right behind a table `system_time as of`, `system_time all`, `system_time between` and `system_time from` are offered. Behind a condition only what locks rows is, and MySQL without history never offers the past.

**Why it exists.** `sysdate` and other functions stood there, which cannot come after `for`.

**Checked by.** `app/complete.blood`.
