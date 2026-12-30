# INSTALL-08 It runs on older processors

**Steps.** On Linux, start the program on an emulated processor of 2012 (Ivy Bridge), on one of 2008 (Nehalem) and on the plainest 64-bit one there is. On the one of 2012 also ask PostgreSQL, MySQL, ClickHouse and SQL Server something, write a CSV, JSON, Excel and Parquet file, and open the window.

**Expected.** It starts on all of them. The answers are right, the files are the same to the letter as on a new processor, and the window looks the same.

**Why it exists.** Until 1.1.2 the program ended at once with `SIGILL` on every processor from before 2013, since Blood builds for newer ones unless it is told otherwise (issue 166).

**Checked by.** `tools/processors.py`, and with `quick` on GitHub for the program that people download
