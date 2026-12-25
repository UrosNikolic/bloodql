# OBJ-13 An edit in MySQL stays in its own database

**Steps.** Connect to one MySQL database. Open a procedure, a function, a trigger and an event of another one, press Edit and run what comes up. Do the same with everything on MySQL 8.0 and 9.

**Expected.** Each one is made again in the database it was in, and a trigger on its own table. Nothing moves, and nothing is lost.

**Why it exists.** MySQL leaves the database out of the scripts it shows. The old one was deleted where it was, and the new one was made in the database that happened to be open.

**Checked by.** `app/objects.blood`, `app/objects_tests.blood`
