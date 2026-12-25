# LONG-01 Scrolling through 5,000 tables

**Steps.** Open a database with 5,000 tables and turn the wheel over the list of tables for a long way.

**Expected.** The middle frame takes 8.5 ms or less, and every row that shows has its name.

**Why it exists.** The list drew every table for each picture, and took 30 ms for it.

**Checked by.** `many_tables` in `tools/measure.py`
