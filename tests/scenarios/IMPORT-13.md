# IMPORT-13 Rows that are there already are changed, left alone or refused

**Steps.** Import files whose rows are partly in the table, with only some of the columns, with a key that comes twice, with keys without a value, matched by the main key, by another unique key and by a key of two columns with odd names. Do it once for each of the three choices, and once with new rows that do not fit.

**Expected.** Only rows with the same key change, also when the rows come from another database, and only the columns of the file. Of a repeated key the last row counts when rows are updated, and the first one when they are left alone. Refused means that nothing at all changes. The counts are shown before anybody allows it, and they are right, also when memory holds other digits behind them. ClickHouse says that it has no such keys.

**Why it exists.** A file with an id and a new price is what people import most often, and a plain insert refuses it. The question before an import once said that 18,446,744,073,709,547,610 rows were new, because a number was read past its end.

**Checked by.** `tools/matching.py`
