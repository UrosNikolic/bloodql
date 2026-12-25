# ALTER-08 A new table from the form

**Steps.** Press the plus beside the search and choose New table. Type a name and some columns, choose types and defaults from their lists, and press Create table. Do it in PostgreSQL, MySQL, ClickHouse and SQLite, with odd names too. Type twelve columns in a short window with only the keyboard. Then create the same one again, and one with a type that does not exist.

**Expected.** The SQL below the columns follows every key. Enter and Tab go on to the next field and the list follows. The table is there, opens by itself and has the columns, key and defaults that were asked for. A name that is taken is refused before anything runs. What the database refuses is said in the form, and everything typed stays, also after closing it.

**Checked by.** `app/making.blood`, `app/making_tests.blood` and `making_tables` in `tools/measure.py`
