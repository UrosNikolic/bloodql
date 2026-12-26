# COMPARE-10 New columns at the end of an SQLite table are added in place

**Steps.** Compare two SQLite schemas where a table of the other one has more columns at its end and an index on one of them. Apply it. Then put a new column in the middle and compare again.

**Expected.** The columns at the end come with `alter table` and nothing is written again. Linked rows stay. A column in the middle, a rule, a key or a value that has to be worked out makes the table again as before. Afterwards nothing differs.

**Why it exists.** Every new column made the whole table again. On a big table that takes long, and Cloudflare counts every row written.

**Checked by.** `app/compare_tests.blood`
