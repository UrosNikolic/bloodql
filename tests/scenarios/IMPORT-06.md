# IMPORT-06 An SQL file runs whole

**Steps.** Run an SQL file with functions, comments and `copy` blocks, then one with a mistake in the middle.

**Expected.** The first does all it says. The mistake is named with its line, and PostgreSQL, SQLite and SQL Server are as they were before. SQL Server gets everything up to a `GO` at once, and still the line in the middle of it is named. MySQL and ClickHouse cannot take a statement back, and the answer says so.

**Checked by.** `tools/arriving.py`
