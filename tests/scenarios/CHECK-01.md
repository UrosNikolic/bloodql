# CHECK-01 A name that is not there is marked

**Steps.** Look at queries with mistyped tables, schemas, columns and other names.

**Expected.** Only the wrong word is marked. The words say what is missing, and what was probably meant when something is close enough.

**Checked by.** `app/check_tests.blood`
