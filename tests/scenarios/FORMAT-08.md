# FORMAT-08 A UUID in bytes is edited and deleted on every engine, also as the key

**Steps.** On PostgreSQL, MySQL and SQLite make a table whose key and another column are bytes. Type a UUID into the second row and save. Change the value from somewhere else and save an older edit. Then delete a row.

**Expected.** The stored bytes are exactly those of the UUID. The late edit is refused, and only the one row goes. Nothing of a value but its digits gets into a statement.

**Why it exists.** Rows with a key of bytes could not be edited in MySQL and SQLite.

**Checked by.** `app/formats_tests.blood`
