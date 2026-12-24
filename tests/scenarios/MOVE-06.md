# MOVE-06 Tables in parts and tables that point at each other

**Steps.** In PostgreSQL, make a schema with a table that is split by date and one of its parts split again by kind, a view on it, and two tables that point at each other. Copy the schema into a schema of another name, into MySQL and into SQLite. Then copy orders and their lines without the customers, and in SQLite a table whose rows point at rows that stay behind.

**Expected.** Every row arrives. In PostgreSQL the parts and the parts of a part are there as well, and the view says the same. In MySQL and SQLite the split table is one plain table. The link to the customers is left out without an error, and the one between lines and orders is there. For SQLite the answer says that rows point at something that did not come along.

**Checked by.** `tools/several.py`
