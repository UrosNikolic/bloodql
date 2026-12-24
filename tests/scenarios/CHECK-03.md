# CHECK-03 A change is counted by the rows it would touch

**Steps.** Turn updates and deletes of every engine into a query that counts.

**Expected.** The count has the same table and the same conditions. A change over several tables gives no count, since it could be wrong.

**Checked by.** `app/check_tests.blood`
