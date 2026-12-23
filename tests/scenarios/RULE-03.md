# RULE-03 encrypted columns on Postgres

**Steps.** Open a table with an encrypted text, an encrypted JSON value, a picture and a key version in every row, with one rule for the type and one for the table. Scroll to the end, open a long value, show one column as stored and back, write a wrong filter, and use a wrong key.

**Expected.** Text and JSON are readable in every row. The picture shows as stored. A long value comes whole when opened. Such a column cannot be edited or filtered by value. The wrong filter is not blamed on a rule. With the wrong key everything shows as stored, and the reason is said once.

**Checked by.** `app/through_tests.blood`
