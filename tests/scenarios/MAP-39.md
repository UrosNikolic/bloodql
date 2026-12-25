# MAP-39 Changing the schema from the diagram

**Steps.** Drag from the edge of a column to a column of another table, in both directions. Try a column that can hold a value twice, a pair that is linked already, and a view. Right click a column to rename or delete it, a heading to rename the table or add a column, and empty ground to make a table. Type `email text not null default 'x'` for a new column, and a name without a type. Review and save, in PostgreSQL, MySQL and SQLite. Do it in a small window, in the light theme, and with a read-only connection.

**Expected.** A line shows where it will end, and becomes a foreign key from the column that holds the value to the key. Names are typed where they stand. New names, columns and links are green and what goes away is red until it is saved. Nothing is written before the review. After saving, the diagram shows what the database has, with every table where it was. What cannot work is refused with the reason, and a read-only connection offers none of it.

**Checked by.** `app/drawing.blood`, `app/drawing_tests.blood` and `drawing_changes` in `tools/measure.py`
