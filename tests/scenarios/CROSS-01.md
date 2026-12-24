# CROSS-01 Every type has one that holds the same

**Steps.** Ask for the type a column of each kind would get in each of the other databases.

**Expected.** Whole numbers, exact numbers, times, bytes, lists and JSON get a type that keeps every value. A free `numeric` becomes the widest exact type, and text in SQLite, which rounds after 15 digits.

**Checked by.** `app/crossing.blood`
