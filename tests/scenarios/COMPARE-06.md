# COMPARE-06 Views on a table that changes are made again

**Steps.** Compare two Postgres schemas where a column that three views use changes its type. The views use each other in the opposite order of their names, and one may be read by others. Go there and back again.

**Expected.** The views are deleted and made in the right order, with their notes and who may use them. A view that uses nothing of it is left alone.

**Why it exists.** Postgres refuses to change a column while a view uses it.

**Checked by.** `app/compare_tests.blood`
