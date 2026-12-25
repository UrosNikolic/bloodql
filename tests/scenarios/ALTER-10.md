# ALTER-10 Triggers

**Steps.** Press Add trigger on the structure page of a table in PostgreSQL, MySQL and SQLite. Choose when it runs, type what it does and press Enter. In PostgreSQL also choose a function that is there already, and several events. Change a row. Type something the database refuses. Delete a trigger and review it. Do it in a small window too, where the button is in the three dots menu.

**Expected.** The SQL follows every choice and all of it can be read. The trigger does what was typed. PostgreSQL gets the function and its trigger together or not at all. What is refused is said in the form, and what was typed stays. ClickHouse has no such button. A deleted trigger goes away only after the review.

**Checked by.** `app/firing.blood`, `app/firing_tests.blood` and `making_triggers` in `tools/measure.py`
