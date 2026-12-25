# FAR-03 The line breaks in the middle of a change

**Steps.** Change 20,000 rows over SSH without finishing, and kill the line. Do it with both journals of SQLite.

**Expected.** Nothing of the change is there, the file is whole and another program can write at once. BloodQL says that nothing was kept, and the next question makes a new line.

**Checked by.** `tools/private.py far`
