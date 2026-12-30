# MARIA-18 The editor marks nothing in SQL that MariaDB runs

**Steps.** Write 33 statements that MariaDB understands, such as `for system_time all`, `returning`, `limit rows examined`, `cycle … restrict`, `next value for` and `set statement … for`, on MariaDB 10.6 and 13.1. Run each and take it back.

**Expected.** Every one runs, and none of them has a word underlined as unknown.

**Why it exists.** A query that BloodQL had written itself once had `row_start` underlined.

**Checked by.** `app/check_tests.blood`, against the servers of the lab.
