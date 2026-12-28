# MSSQL-58 A new table gets text columns that are quick to load

**Steps.** Import files into tables that do not exist yet, with short texts, texts of 4,000 and 4,001 letters, and 100,500 rows of which the last ones were never looked at. Then files whose only long text comes after those, also with letters outside the basic plane, and beside rows that do not fit.

**Expected.** The columns become `nvarchar(255)`, `nvarchar(4000)` or `nvarchar(max)`, whatever is the smallest with enough room, and `nvarchar(4000)` where rows are left that nobody looked at. Every value arrives whole, and a short column can have an index. When a longer text comes late, the import begins again by itself with `nvarchar(max)`, and no row is missing. Rows that do not fit are named once.

**Why it exists.** Every text became `nvarchar(max)`. A million orders took four to nine seconds instead of two, and the speed was only ever measured on a table that was there already.

**Checked by.** `tools/in_order.py`
