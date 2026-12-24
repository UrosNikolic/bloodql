# IMPORT-06 An SQL file runs whole

**Steps.** Run an SQL file with functions, comments and `copy` blocks, then one with a mistake in the middle.

**Expected.** The first does all it says. The mistake is named with its line, and PostgreSQL and SQLite are as they were before. MySQL and ClickHouse cannot take a statement back, and the answer says so.

**Checked by.** `tools/arriving.py`
