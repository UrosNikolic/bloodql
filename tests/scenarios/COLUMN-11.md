# COLUMN-11 Rearranging a million loaded rows

**Steps.** Load a million rows of six columns, then move the last column to the front.

**Expected.** It takes less than 300 ms, and every value stays with its column and row.

**Checked by.** `app/sort_speed_tests.blood`
