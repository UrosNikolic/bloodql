# COMPARE-04 The same in ClickHouse

**Steps.** As COMPARE-01, with one table that has another order. On ClickHouse 24 and 26.

**Expected.** Everything matches but the order, which is named as something to do by hand.

**Why it exists.** ClickHouse cannot change the order of a table in place.

**Checked by.** `app/compare_tests.blood`
