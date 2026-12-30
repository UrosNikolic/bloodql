# MARIA-03 The details tell what is inside, with a script that makes it again

**Steps.** Look at the details of every object in `lab/objects.mariadb.sql`. Drop it, run its script, and look again.

**Expected.** The details are the same the second time.

**Why it exists.** Sequences and packages have scripts of their own, and before 11.4 a package only works in the mode of Oracle.

**Checked by.** `app/mariadb_tests.blood`, against the servers of the lab.
