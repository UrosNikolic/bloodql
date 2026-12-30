# COMPARE-01 A Postgres schema becomes the same as another

**Steps.** Compare two schemas that differ in types, columns, defaults, numbering, keys, links in a circle, indexes, triggers, policies, notes, views and functions. Run the script and compare again. Then make everything in the lab schema from nothing. On every Postgres from 9.4 on. Have a column that counts by itself among them.

**Expected.** Nothing differs afterwards, and the rows that were there still are. A sequence belongs to the column it counts for, in the schema it was made in.

**Why it exists.** A script that is almost right is worse than none.

**Checked by.** `app/compare_tests.blood`
