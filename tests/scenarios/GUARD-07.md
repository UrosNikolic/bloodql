# GUARD-07 Nothing hidden leaves an engine

**Steps.** On PostgreSQL, MySQL, ClickHouse and SQLite, read a table with personal data, break a unique key, and export in every form.

**Expected.** No value that is hidden is in the rows, the errors or the files. Emails and phone numbers inside a note are hidden as well. The Server page shows statements of others without their texts.

**Why it exists.** A phone number in the middle of a note once stayed visible.

**Checked by.** `app/hiding_tests.blood`
