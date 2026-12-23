# COMPARE-02 The same in MySQL

**Steps.** As COMPARE-01, with a trigger and a function whose bodies have semicolons, on MySQL 8.0 and 9.

**Expected.** Nothing differs afterwards, and the rows are kept.

**Why it exists.** MySQL names nothing with its database in triggers and functions, so they could land in the wrong one.

**Checked by.** `app/compare_tests.blood`
