# EXPLAIN-22 Brackets in the name of a table stay in a plan

**Steps.** On MySQL, SQLite, ClickHouse and SQL Server explain statements over a table called `Customer Master (DO NOT USE)`, once without an index that helps and once through an index with a space in its name.

**Expected.** The sentences and the advice name the whole table and the whole index. SQL Server offers an index before the statement ran, as the others do. What MySQL keeps for a moment is not taken for a table.

**Why it exists.** The plan said that it reads Customer Master, and offered no index, because the name was cut at its bracket.

**Checked by.** `app/steps_tests.blood`, `app/sqlserver_tests.blood`
