# DUCK-11 A file goes into a table whole or not at all, and every row that does not fit is named

**Steps.** Import a CSV with good and bad rows into tables with rules, lists and sequences, once all or nothing and once leaving out what fails.

**Expected.** All or nothing leaves the table as it was. Otherwise the good rows are in, and every row that stayed out is named with its reason.

**Checked by.** `app/duck_load_tests.blood`, on files in the lab folder.
