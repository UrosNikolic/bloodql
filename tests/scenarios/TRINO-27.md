# TRINO-27 A statement with values reads as somebody wrote it

**Steps.** On Trino, run a query with a value twice, each time with another one, and filter a table in the grid. Open Costliest statements, open that query, and look at Running now while a slow one with a value runs.

**Expected.** The statement stands there as it was written, with its place for the value, and not wrapped in `EXECUTE IMMEDIATE`. Both runs are one line. Opening it shows a plan, made with the value of one of the runs.

**Why it exists.** Trino keeps the wrapped text, so every value made a line of its own and none of them could be explained.

**Checked by.** `app/said_trino.blood`, `app/server_tests.blood`
