# TRINO-28 Hidden personal data stays hidden on Trino

**Steps.** On Trino, hide personal data and open a table with an email address. Read `show stats for` that table, its `"…$files"` and `"…$partitions"`, and the hidden columns `"$path"` and `"$partition"`. Send a query as a text through `execute immediate` and through `table(shop.system.query(…))`. Rename the column in a pattern, in `json_table` and behind `table(…)`. Open Costliest statements, and stop a query from Running now.

**Expected.** The table shows dots in place of the address. Each of the ways around it is refused with the reason. Statements stand there without their values. Stopping a query works.

**Why it exists.** The smallest and largest value of a column stand in the statistics of a lake and beside its files.

**Checked by.** `app/hiding_tests.blood`, together with GUARD-06 and GUARD-07
