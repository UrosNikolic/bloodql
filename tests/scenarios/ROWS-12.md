# ROWS-12 Amounts and counts stand on the right

**Steps.** Open a table with whole numbers, decimals and ids, and run a query that counts and sums, on each kind of database.

**Expected.** Every number lines up on the right with the name of its column above it, whole numbers too, also inside `Nullable` of ClickHouse. A number that names a row, as in `id` or `customer_id`, stays on the left, and so do lists and yes or no.

**Why it exists.** A count stood on the left right beside a sum on the right.

**Checked by.** ROWS-12
