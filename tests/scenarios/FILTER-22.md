# FILTER-22 Numbers that show as times are asked about like times

**Steps.** Open a table with a number that shows as a time, such as `createdAt` on Convex or seconds on PostgreSQL, MySQL, SQLite, ClickHouse and SQL Server. Click the filter sign, choose that column and open the list of comparisons. Choose is in the last and type `7 days`, apply, then open the choices again.

**Expected.** The list says is on, is before, is after and is in the last, the same words as the chosen one. Rows of the last seven days show, also tomorrow with the same kept filter. The choices are read back as they were.

**Why it exists.** The chosen comparison said is on while the list said is, and the last days could only be asked for with a date worked out by hand.

**Checked by.** `app/where.blood` and by hand
