# MAP-27 Guesses hold up against real foreign keys

**Steps.** Read schemas that have foreign keys, forget the keys, guess, and compare.

**Expected.** Not one guess leads somewhere else than the real key. What is missed has a name that says nothing about the table.

**Checked by.** `app/guess_tests.blood`
