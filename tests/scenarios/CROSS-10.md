# CROSS-10 Odd days and numbers, told by their key

**Steps.** In Postgres, make a table with a primary key and rows with `infinity`, a day before the year one, a day after 9999 and a `NaN`. Copy it into every kind of database, then once more leaving out what does not fit.

**Expected.** Postgres takes all rows. SQLite takes all but the `NaN`, and the days are what they were. The others name each row by its key instead of a number, with the column, the value and what the database cannot keep. Without those rows the others arrive.

**Why it exists.** A copy from Postgres to Postgres refused days that Postgres has itself, and "Row 3" said nothing, since a table gives its rows in any order.

**Checked by.** `tools/crossing.py`
