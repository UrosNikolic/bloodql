# BOARD-19 The query behind a mark shows the rows that were counted

**Steps.** Turn queries that group by position, by name and by expression back into the rows of one group, with texts that hold quotes and SQL words. Try queries that cannot be turned around.

**Expected.** Conditions stay in brackets, empty values become is null, and quotes are doubled. Unions, windows, distinct and groups that are not shown give nothing instead of a guess.

**Why it exists.** Rows that do not add up to the number clicked would be worse than none.

**Checked by.** `app/behind.blood`
