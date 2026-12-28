# FOLLOW-03 A link that leads nowhere is not offered

**Steps.** Right-click a cell of a foreign key that is null, or of an id on Convex that is not set.

**Expected.** The menu has no "Open in …". With a value in the cell it is there.

**Why it exists.** It was there for empty cells too, and choosing it did nothing.

**Checked by.** `app/follow_tests.blood`
