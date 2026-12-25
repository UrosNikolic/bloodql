# LIB-10 A query never gets the versions of another one

**Steps.** Delete a query and rename another one to its name. Bring the deleted one back. Delete a query that has the name of a folder.

**Expected.** Each keeps its own earlier versions, the deleted one too when it comes back. After a month the versions of deleted queries go as well.

**Why it exists.** A renamed query showed the versions of the deleted one, and its own were left behind.

**Checked by.** `app/owing_tests.blood`
