# PICK-08 Keys that are faster than the database choose what was typed

**Steps.** Edit a cell that links to another table, type a part of a name, and press Down and Return before the list has changed. Do the same with a key that is typed in full.

**Expected.** The keys wait for the rows that were searched for, and one of those is chosen. A key that is typed in full is taken at once.

**Why it exists.** On a slow connection the row of the old list was chosen, which is a wrong link.

**Checked by.** `app/picking_tests.blood`
