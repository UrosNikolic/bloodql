# ALTER-04 Changing a ClickHouse table

**Steps.** Rename, add and drop a column, change a type, a default, a note and whether a value is required, and add an index, all at once. Then require a value in a column with empty ones. On ClickHouse 24.8 and the newest.

**Expected.** The server describes what was asked for. The last change is refused, and the empty value is not filled in.

**Checked by.** `app/changes_tests.blood`
