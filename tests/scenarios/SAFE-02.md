# SAFE-02 A batch changes everything or nothing

**Steps.** Save two changes, one of them to a row that is gone.

**Expected.** A conflict is reported and neither change is made. Without the lost row, both are.

**Why it exists.** Half a save is worse than none.

**Checked by.** `app/db_tests.blood`
