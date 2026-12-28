# CONVEX-47 A join takes the shorter way on its own

**Steps.** On a table with 20,000 documents, join another table to it over a field without an index. Then join 30 of its documents to itself by `_id`, and then 3,000 of them. Do the same with small tables on the cloud.

**Expected.** Without an index the table is read once and not again for every row, so the first join takes seconds at most and not minutes. The 30 documents are asked for by their ids, and the rest of the table is not read. With 3,000 it reads the table once. The count of read documents beside the time says the same.

**Why it exists.** Every question is a trip to Convex. A join over a field without an index read the whole table four times before it changed its mind, small tables were asked bit by bit where one answer holds all of them, and a join for 20 rows read a whole large table.

**Checked by.** `tools/convex.py`, check `cost`.
