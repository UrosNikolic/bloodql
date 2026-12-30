# DUCK-29 Triggers made in the form run on DuckDB

**Steps.** Make triggers for new, changed and deleted rows, for every row and once for a statement. Take one away through the review.

**Expected.** They run. The form only offers what DuckDB takes, which is after a change and one kind of change at a time.

**Why it exists.** The form wrote a trigger the way SQLite wants it.

**Checked by.** `app/duck_hand_tests.blood`, on files in the lab folder.
