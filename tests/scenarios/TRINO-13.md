# TRINO-13 A table is made, changed and renamed the way Trino writes it

**Steps.** On an Iceberg catalog behind Trino, make a table with the form. Add a column with a note, change a type, let a column be empty, write notes, rename columns, the table, a view and the schema, and delete a column.

**Expected.** Each change is there afterwards. What Trino cannot do, such as an index, a key or a column that has to have a value from now on, is refused before anything runs, and the app says why.

**Why it exists.** Trino 484 finds no column with quotes in `drop not null`, so its name is written without them.

**Checked by.** `app/trino_tests.blood`, against the server `tr484` of the lab.
