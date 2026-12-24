# RULE-04 rules on MySQL and ClickHouse

**Steps.** Use a rule with a secret value and one with a shown value on MySQL, and one on ClickHouse.

**Expected.** Every rule works the same. On ClickHouse rows of such a table are not edited until the column shows as stored.

**Checked by.** `app/through_tests.blood`
