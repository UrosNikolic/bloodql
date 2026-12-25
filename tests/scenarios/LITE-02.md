# LITE-02 A column that was worked out is a number when all of its values are

**Steps.** Ask SQLite for counts, averages, texts, nothing at all, raw bytes and a column made without a type. Mix whole numbers, other numbers and texts in one column.

**Expected.** Counts and averages are numbers on screen, in copies and in files. One text among them keeps the column as it is. A column without a type of its own keeps none.

**Why it exists.** A count was written as text into JSON.

**Checked by.** `app/db_tests.blood`
