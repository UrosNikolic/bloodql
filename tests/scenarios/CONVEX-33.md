# CONVEX-33 A query says how much it read

**Steps.** Run a sum over a whole table, a query for one document by its id, one with a filter on an indexed field and one with a filter on a field without an index.

**Expected.** Where Convex had to send more documents than the answer has rows, the line above the rows says from how many, such as 1 row in 120 ms from 800 documents. A filter without an index says that it searched without one. Nothing more is said when only what shows was read.

**Checked by.** `tools/convex.py`, `app/answers.blood`
