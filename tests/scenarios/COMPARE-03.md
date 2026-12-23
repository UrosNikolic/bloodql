# COMPARE-03 The same in SQLite

**Steps.** As COMPARE-01, for a table that others link to with on delete cascade and that has a column called key.

**Expected.** Nothing differs afterwards, and the linked rows are still there.

**Why it exists.** Making a table again deletes it for a moment, which would take linked rows along.

**Checked by.** `app/compare_tests.blood`
