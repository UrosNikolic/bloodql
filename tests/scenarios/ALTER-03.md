# ALTER-03 Changing a MySQL table

**Steps.** Rename, add and drop a column, change a type, a default, a note and whether a value is required, and add an index, all at once. On MySQL 8.0, 8.4 and 9.

**Expected.** The server describes what was asked for. The character set, sorting and note of the columns stay.

**Checked by.** `app/changes_tests.blood`
