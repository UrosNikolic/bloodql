# RUN-03 A huge answer is cut short

**Steps.** Ask for 50 million rows.

**Expected.** It stops at the row limit, says so, and the session still works.

**Why it exists.** It would fill the memory.

**Checked by.** `app/db_tests.blood`
