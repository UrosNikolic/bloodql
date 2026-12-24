# IMPORT-01 Names from a file become names a database takes

**Steps.** Look at files whose columns are called `Order ID`, `Größe`, `2nd price`, twice the same, or nothing at all.

**Expected.** Each gets a plain name in small letters with underscores, no two are the same, and none is empty.

**Checked by.** `app/intake.blood`
