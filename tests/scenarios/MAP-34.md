# MAP-34 The same links are guessed in every database

**Steps.** Make buyers, sales, sale_lines and products without foreign keys in all four kinds of databases. Keep one guess and remove another.

**Expected.** The same four links are guessed everywhere. The answers are remembered, only the kept link goes into DBML, and the database stays as it was. A table in the same schema always counts before one of the same name elsewhere.

**Why it exists.** With two databases on one ClickHouse server, a column pointed at a products table of the other one.

**Checked by.** `tools/linking.py`, `app/guess.blood`
