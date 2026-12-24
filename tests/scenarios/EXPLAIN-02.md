# EXPLAIN-02 A step is charged for its own work only

**Steps.** Read a kept Postgres plan with two workers, a left join and a step that never ran.

**Expected.** The time of a step leaves out the steps below it. Workers count side by side, and the slowest step is the scan.

**Checked by.** `app/explain_tests.blood`
