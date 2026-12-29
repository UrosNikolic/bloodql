# MOVE-03 A whole shop goes from every database into every other one

**Steps.** Fill a shop with six tables in PostgreSQL, MySQL, SQLite and ClickHouse. It has links over two columns, a table that points at itself, a computed column, an own type, a name with a space and a quote, and an empty table. Copy all of it with one call from each into each.

**Expected.** Every table has as many rows as before and the totals agree. All three links and the index are there wherever the engine has them. Between two of one kind every index has its name, views on views work, a new row gets the next number after the last one there was, and deleting a customer takes the orders along.

**Checked by.** `tools/several.py`
