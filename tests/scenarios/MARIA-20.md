# MARIA-20 MariaDB behind a proxy that says it is MySQL

**Steps.** Connect to MariaDB 10.6, 11.4 and 13.1 through a program that greets as MySQL 8.0.30, as ProxySQL does. List the tables, look at one, ask for the sizes and run a query. Do the same with MySQL behind it.

**Expected.** Everything is told as without the program between. MariaDB is known as MariaDB, and MySQL as MySQL.

**Why it exists.** Only the greeting was asked, so Data and Schema said "Unknown table 'user_attributes' in information_schema".

**Checked by.** `tools/proxied.py`
