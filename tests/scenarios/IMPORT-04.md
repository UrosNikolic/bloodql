# IMPORT-04 What was exported comes back the same

**Steps.** Export a table with awkward values from PostgreSQL, MySQL, ClickHouse and SQLite in every form, and import each file again. ClickHouse also has lists, tuples and maps inside each other.

**Expected.** Both tables hold the same values.

**Checked by.** `tools/arriving.py`
