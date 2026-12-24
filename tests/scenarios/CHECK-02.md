# CHECK-02 What a statement makes up itself stays unmarked

**Steps.** Look at right queries with names from `with`, functions, windows, casts, other names for columns, and tables made in the same text.

**Expected.** Nothing is marked. A half written statement is not marked either.

**Why it exists.** A line under something that is right is worse than none.

**Checked by.** `app/check_tests.blood`
