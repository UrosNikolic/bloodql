# ALTER-06 Changing a table in the window

**Steps.** Open the structure of a Postgres table. Rename a column, make it required, add another, review and save. Do the same with a rule on a SQLite column.

**Expected.** Nothing reaches the database before Save. Then everything arrives together, and rows and indexes stay.

**Checked by.** `tools/measure.py`
