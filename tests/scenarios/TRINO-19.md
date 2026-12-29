# TRINO-19 Whole schemas go into Trino, out of it and stay the same inside of it

**Steps.** Copy a shop from PostgreSQL into a catalog of Iceberg, of Hive and of memory. Copy it from there into PostgreSQL, MySQL, SQLite and ClickHouse. Copy a schema of the lake with views on views, a materialized view, lists, notes, partitions and a sort order into another schema of the lake.

**Expected.** Every table has the same number of rows and the same sum. The copy inside of the lake keeps its views, notes, format, partitions and order, and has files of its own.

**Why it exists.** The script of a table says where its files are. A copy that keeps that line would share them with the first table.

**Checked by.** `tools/trino_copies.py`, against the servers of the lab.
