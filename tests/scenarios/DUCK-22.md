# DUCK-22 A backup is an exact copy, and one that comes back leaves the old file beside it

**Steps.** Back up a file while it is in use, change it, and bring the backup back.

**Expected.** The copy has every row and object. The file from before is kept beside the one that came back.

**Checked by.** `app/duck_home_tests.blood`, on files in the lab folder.
