# MARIA-08 Types that only MariaDB has go everywhere and come back

**Steps.** Copy a table with `uuid`, `inet4`, `inet6`, `vector`, JSON, every number and every time from MariaDB 10.6, 11.4 and 13.1 into every other database and back.

**Expected.** Every value is the same afterwards. A type the other side does not have becomes the closest one it has.

**Why it exists.** An older MariaDB has fewer of these types than a newer one.

**Checked by.** `tools/maria_kinds.py`, against the servers of the lab.
