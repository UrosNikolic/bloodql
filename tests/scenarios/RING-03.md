# RING-03 secret values are read together, and one that is missing is null

**Steps.** Keep a value with quotes and two lines in the keyring. Read it together with one that was never kept.

**Expected.** The first comes back exactly as it was. The second is null and not an error.

**Checked by.** `app/secret_tests.blood`
