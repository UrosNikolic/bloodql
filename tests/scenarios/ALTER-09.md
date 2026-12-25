# ALTER-09 Another name for anything

**Steps.** Rename a view, a function, a sequence, a type and one of its values, an index, a rule, a trigger and a schema in PostgreSQL. Do the same with a view, an event and an index in MySQL and with a view and a dictionary in ClickHouse. Rename a table on its structure page and press Ctrl S. Have views, functions, saved queries and boards that use the old names. Do it in a small window too.

**Expected.** The old name is selected, so typing replaces it. The SQL follows every key. Everything that uses the old name is listed before anything is saved, those that need work first, and those that the database changes by itself say so. A saved query of another connection is not listed. A name that is taken is refused. What was open stays open. Things that a database cannot rename have no button for it.

**Checked by.** `app/renaming.blood`, `app/renaming_tests.blood` and `renaming_things` in `tools/measure.py`
