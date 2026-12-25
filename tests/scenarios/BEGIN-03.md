# BEGIN-03 Reading stops at the limit

**Steps.** Set one second and ask for something that takes twenty, then something that changes and takes longer than a second.

**Expected.** The first is stopped with a sentence that names the limit, and the next question works. The second is left alone.

**Why it exists.** A forgotten question can slow down everybody on a live server. Half an index helps nobody.

**Checked by.** `app/begin_tests.blood`
