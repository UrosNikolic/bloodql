# PACK-01 Every value comes back whole

**Steps.** Read 401 rows with values of every length from empty to 400, nulls beside empty text, and one value of 6 million characters. Look them up backwards.

**Expected.** Every value, null and empty text is exactly what the database holds.

**Why it exists.** Rows are packed tightly to save memory, and a mistake there would show wrong data.

**Checked by.** `app/db_tests.blood`
