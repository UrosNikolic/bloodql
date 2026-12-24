# PARAM-05 Values reach every engine as what they are

**Steps.** Send text, numbers, dates, times, yes or no, null and lists to Postgres 14 and 19, MySQL 8.0 and 9, ClickHouse 24 and 26, and SQLite.

**Expected.** Every value comes back as it was sent. A quote in a value is only a letter.

**Why it exists.** A value written into the text of a query is how changes nobody wanted get in.

**Checked by.** `app/params.blood`
