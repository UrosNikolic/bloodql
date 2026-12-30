# MARIA-10 Values of every type are changed, added, found again and guarded

**Steps.** Open a table with a column of every type. Change each value in the window, add a row, and filter for the value. Change one that somebody else changed meanwhile.

**Expected.** The new value is stored exactly and the filter finds its row. The change that came second is refused, and nothing is saved over the other one.

**Why it exists.** Vectors cannot be compared in MySQL, and JSON is only text in MariaDB.

**Checked by.** `app/maria_window_tests.blood`, against the servers of the lab.
