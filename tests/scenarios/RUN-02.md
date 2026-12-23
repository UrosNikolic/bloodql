# RUN-02 A slow question can be stopped

**Steps.** Run pg_sleep(30), stop it, and run something else.

**Expected.** It stops within five seconds and the next question works.

**Why it exists.** Nobody should have to wait for a mistake.

**Checked by.** `app/db_tests.blood`
