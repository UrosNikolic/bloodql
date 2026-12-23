# ALTER-07 New keys, checks and links

**Steps.** Add a primary key, a unique rule, a check and a link to a table that has rows, on every engine. Try rows that break each. Build a Postgres index without blocking.

**Expected.** Good rows stay, bad rows are refused, and a rule that existing rows break changes nothing. In the window, the review says who has to wait, and the index follows by itself.

**Checked by.** `app/changes_tests.blood` and `tools/measure.py`
