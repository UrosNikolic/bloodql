# ROWS-16 Tables without a primary key

**Steps.** On every engine open a table without a primary key that has a unique index over columns that are never empty, one whose unique column may be empty, and one with nothing unique. Edit a value, add a row, duplicate one, paste rows and delete one in each. Save.

**Expected.** With the unique index everything works, and the save changes one row. In the others new rows, copies and pasted rows can be added and saved, a new row can be edited before that, and changing or deleting an old one is refused with the reason. A partial index and one over an expression count for nothing.

**Why it exists.** Such a table took no changes at all, not even a new row.

**Checked by.** `app/ops_tests.blood`, `app/sqlserver_tests.blood`, `app/follow_tests.blood`. Saving by hand on 28 December 2026.
