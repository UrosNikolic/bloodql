# COMPLETE-14 A table comes with a short name

**Steps.** Take a table from the suggestions after `from` and after `join`, then the same table again. Take one before a name that is there already, one that the query calls by its whole name, and one after `insert into`, `update` and `delete from`. Type a whole name and press Enter. Turn it off in Settings under Queries.

**Expected.** After `from` and `join` the table comes as `orders o`, and as `orders o2` when `o` is taken. Where a second name would be wrong, or would break what is written already, only the table is written. The name is never a word that a database keeps for itself. Enter behind a whole name starts a new line. When it is turned off, tables come as they are.

**Checked by.** `app/complete.blood`, `tools/aliases.py`, `tools/measure.py`
