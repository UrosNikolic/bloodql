# TALK-30 An error of the database could hold a row

**Steps.** With the assistant on names only, let a question fail with an error that repeats a value, such as a duplicate key or a text that is no number, on every kind of database. Press Ask why as well.

**Expected.** The model hears what went wrong without the value. Errors about the SQL itself reach it whole.

**Why it exists.** The server quotes rows in its errors, also ones that the assistant may not see.

**Checked by.** `app/asking_tests.blood`
