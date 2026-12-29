# TRINO-18 A measured plan says what made it slow

**Steps.** On Trino, measure a query that keeps few rows of a large table, one that pairs every row with every other, and a small ordinary join. Read the words beside each step.

**Expected.** The first two say what is slow and what helps. The third has nothing to complain about. Every step has a sentence that says what it does.

**Checked by.** `app/trino_tests.blood`, against the server `tr484` of the lab.
