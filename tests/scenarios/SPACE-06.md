# SPACE-06 A database that goes away does not refuse the sizes

**Steps.** Create and delete databases on PostgreSQL 19 without a pause. Meanwhile let an agent read the sizes 150 times, and look again 60 times on the Space page. Then leave a database behind that was only half deleted, which PostgreSQL marks with a limit of -2, and look again.

**Expected.** The sizes come every time. The database that went away is simply not in the list. The one that is half deleted is there without a size.

**Why it exists.** PostgreSQL refuses the whole answer when a database is deleted while its size is counted, and the page showed that refusal with nothing else. After a delete that was cut off it did so every time.

**Checked by.** `a_database_goes` in tools/measure.py
