# EDIT-23 A vector of the wrong length is refused while typing

**Steps.** Type `[1, 2, 3]` into a column of the type `vector(4)`, then `1, 2`. Paste the same. Do it on MariaDB, MySQL 9, PostgreSQL with pgvector and SQL Server.

**Expected.** Typing goes on, with "This column takes 4 numbers, and here are 3." or "This column takes a list of numbers" below the cell. MySQL keeps shorter lists, so there only one that is too long is refused.

**Why it exists.** MariaDB answers with the bytes of the list, which nobody can read.

**Checked by.** `app/edits.blood`.
