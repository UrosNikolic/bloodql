# ADVISE-03 On ClickHouse every advice makes the statement read less

**Steps.** Look for one person in 3 million rows sorted by another column. Take the advice, which is a projection, and measure again.

**Expected.** The finding says how many blocks were read. After the fix it is gone, and the statement is at least twice as fast.

**Checked by.** `app/findings_tests.blood`
