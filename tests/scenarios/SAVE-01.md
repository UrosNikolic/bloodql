# SAVE-01 Saved connections come back the same

**Steps.** Save and read back a Postgres and a SQLite connection.

**Expected.** They are equal, and the password is not in the file.

**Why it exists.** SQLite connections once came back asking for encryption.

**Checked by.** `app/connection.blood`
