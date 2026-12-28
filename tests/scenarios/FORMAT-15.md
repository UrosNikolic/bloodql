# FORMAT-15 The review says a value the way its cell does

**Steps.**

1. Change a time that is kept as a number, a price in cents, a UUID kept in bytes and a status with its own words. Review.
2. Change a size from 1,536,000 to 1,536,001 bytes. Review.
3. Change a field that is missing, and set one to null.
4. Look at the SQL of the review.

**Expected.** Now and After saving read like the cells, a date for a time and a word for a status. Two values that would look the same are written in full. Missing and null say so. The SQL has what is really sent.

**Why it exists.** The cell said 2026-12-02 and the review said 1796178263000.

**Checked by.** `app/rows_tests.blood` and by hand
