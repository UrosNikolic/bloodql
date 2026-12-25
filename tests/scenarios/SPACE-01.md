# SPACE-01 Sizes, dead rows and care on every server

**Steps.** Fill a table on PostgreSQL 14 and 19, MySQL 8.0, 8.4 and 9, and ClickHouse 24 and 26. Read the sizes and the pieces, delete most rows, then run every action there is for the table.

**Expected.** The large table is first and its size is right. Every action works, and afterwards the table is less than half as large, or has one part in ClickHouse.

**Checked by.** app/ops_tests.blood
