# MARIA-11 MariaDB has its own name in links and in the file of connections

**Steps.** Paste links that begin with `mariadb://`, `mariadb+pymysql://` and `jdbc:mariadb:`, with several hosts, a socket and the words for encryption of its own drivers. Save the connection, read it again and copy its link.

**Expected.** Each becomes a connection to MariaDB with the same host, port, database, user and encryption, and the link that is copied begins with `mariadb://`.

**Checked by.** `app/connection.blood`.
