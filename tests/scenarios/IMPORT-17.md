# IMPORT-17 Money goes into Postgres with and without its sign

**Steps.** Import a CSV with 1234.50, "$1,234.56", -3.45 and "$1,000,000.10" into a column of the type money.

**Expected.** All four arrive with their cents.

**Why it exists.** SQL Server has a type with the same name that is written as a plain number, and treating both alike refused every amount with cents.

**Checked by.** `tools/arriving.py`
