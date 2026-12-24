# ADVISE-01 On PostgreSQL every advice makes the statement faster

**Steps.** On PostgreSQL 14 and 19, measure slow statements over 200,000 rows. They lack an index for one or two columns, for `lower(email)`, for text in the middle of a word, for an order and for an inner select. Others sort on disk, skip 150,000 rows, misjudge two columns that belong together, or read a table that needs a vacuum. Take the first advice of each, and measure again.

**Expected.** The first finding names what is wrong with the real numbers. After the fix the finding is gone and the statement is as many times faster as an index should make it. A sort in memory only has to be about as fast, and the words do not promise more. A statement that is fine gets no finding.

**Why it exists.** Advice that was never tried is often wrong.

**Checked by.** `app/findings_tests.blood`
