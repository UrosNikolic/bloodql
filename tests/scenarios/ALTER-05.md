# ALTER-05 Rebuilding a SQLite table

**Steps.** Change types, defaults and rules of a table with an index, a trigger, a view, a computed column and rows in another table that point at it. Then ask for a rule that a row breaks.

**Expected.** Rows, links, index, trigger, view and the next number all stay. The last change does nothing and leaves nothing behind.

**Checked by.** `app/changes_tests.blood`
