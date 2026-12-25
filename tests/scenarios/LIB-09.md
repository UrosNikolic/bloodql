# LIB-09 The history survives a full disk and half a line

**Steps.** Remove one run while there is no room for the new file. Then end the file in the middle of a line, even of a letter, and run a query.

**Expected.** Without room all runs are still there and it says so. After half a line the next run has a line of its own.

**Why it exists.** Removing one run on a full disk emptied the history, and a run after half a line was lost.

**Checked by.** `app/owing_tests.blood`
