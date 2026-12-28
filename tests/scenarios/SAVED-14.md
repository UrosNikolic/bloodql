# SAVED-14 A slow disk never holds up the window

**Steps.** Make every flush to the disk take most of a second. Open a database, go to Queries, type and run a query, go back, change a value and open a table from the search.

**Expected.** Each key does what it should at once, and the window never waits for a file. Everything is on the disk a moment later. Only the note that changes are on their way to the database is written before anything goes on.

**Why it exists.** With a disk that was busy with something else the app stood still for a moment whenever a table opened, and one press could count twice.

**Checked by.** `tools/measure.py` with `tools/slow_disk.c`
