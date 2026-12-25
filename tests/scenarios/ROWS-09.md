# ROWS-09 The first rows of a table

**Steps.** Open a table of half a million rows twelve times, and ask the server for the same rows directly in between.

**Expected.** The slowest opening takes at most 30 ms longer than the server itself.

**Checked by.** `app/pages_speed_tests.blood`
