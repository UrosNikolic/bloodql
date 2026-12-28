# COMPLETE-14 A table comes with a name of its own

**Steps.** Take a table from the suggestions after `from` or `join`, then again for a table already there, and after `insert into`, `delete from` and before an alias that is written already.

**Expected.** After `from` and `join` the table comes as `orders o`, without `as`, and `o2` when `o` is taken. Changes and tables that have a name already stay bare.

**Checked by.** `app/complete.blood`
