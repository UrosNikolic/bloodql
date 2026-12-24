# EDIT-12 Changes survive a restart

**Steps.** Change a value and leave it waiting. End BloodQL without a warning to it, open it again and open the database. Save.

**Expected.** The change is marked in its cell, a message says that it is from last time, and saving works. A second window that is open at the same time does not have it, so nothing is saved twice. If BloodQL ended while changes were being saved, the review opens and says so.

**Checked by.** `tools/measure.py`
