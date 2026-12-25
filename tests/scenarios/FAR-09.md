# FAR-09 A file at the other end of a slow line

**Steps.** Open a SQLite file on a computer that is 80 ms away. Open a second session on it. Show 1,000 rows, change one row, import a CSV file of 50,000 rows, and run an SQL file of 1,000 statements.

**Expected.** Only the first session signs in. A page and a change take less than a second, the import and the script less than six.

**Why it exists.** Every statement of a script made the journey twice by itself, which is minutes on such a line.

**Checked by.** `tools/private.py far`
