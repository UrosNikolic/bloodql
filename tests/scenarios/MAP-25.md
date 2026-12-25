# MAP-25 Links are guessed where the database has none

**Steps.** Open the diagram of a ClickHouse database whose columns are called after other tables, such as customer_id, billing_customer_id and ProductID. Have two schemas with a table of the same name, and a view.

**Expected.** Dashed lines lead from those columns to the keys of the tables. A table of the same schema goes first. Two tables that fit as well as each other give no line, columns of another type neither, and views have none.

**Why it exists.** ClickHouse has no foreign keys, so its diagrams were tables without a single line.

**Checked by.** `app/guess.blood`, `tools/measure.py`
