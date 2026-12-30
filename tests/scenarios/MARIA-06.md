# MARIA-06 A copy of another server says how it is doing

**Steps.** Make one server follow another. Look at the server page while it follows, while it is stopped, and after a statement failed on it.

**Expected.** The page says whether it follows, how far it is behind, and the words of the error.

**Why it exists.** MariaDB answers other statements than MySQL here, with other columns.

**Checked by.** `app/mariadb_tests.blood`, against the servers of the lab.
