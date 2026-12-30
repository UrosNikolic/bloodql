# MARIA-13 Only functions the server has are offered, and the connection learns its name

**Steps.** Type the beginning of every function we offer on five versions of MariaDB and three of MySQL, and call each one there. Save a connection as MySQL that leads to MariaDB, and open it.

**Expected.** The server knows every function that is offered. The connection is called MariaDB from then on.

**Why it exists.** The two have grown apart, and `vec_fromtext` is of no use where it is called `string_to_vector`.

**Checked by.** `app/maria_window_tests.blood`, against the servers of the lab.
