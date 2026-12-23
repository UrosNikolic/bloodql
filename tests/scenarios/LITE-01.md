# LITE-01 SQLite is as strict as Postgres

**Steps.** Open a missing file. On a read only session, delete, create, attach and drop after turning query_only off.

**Expected.** The missing file is an error and is not created. Every write is refused, and so is a second statement in one text.

**Why it exists.** SQLite creates missing files by default.

**Checked by.** `app/db_tests.blood`
