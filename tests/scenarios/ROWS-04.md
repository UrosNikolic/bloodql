# ROWS-04 Every kind of Postgres value

**Steps.** Change 11 types at once, delete a row and add one, on Postgres 14 and 19. Then repeat the edit.

**Expected.** All are saved together. The repeat finds newer values and changes nothing. A cast to text once turned `t` into `true` and refused every true or false.

**Checked by.** `app/edits_tests.blood`
