# ADVISE-04 On SQLite every advice changes the way to the rows

**Steps.** Ask for plans of statements without a fitting index, make the index from the advice, and ask again.

**Expected.** The table is read whole before and not after. SQLite measures nothing, so no time is claimed.

**Checked by.** `app/findings_tests.blood`
