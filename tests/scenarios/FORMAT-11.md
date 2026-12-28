# FORMAT-11 Formats in the window, from the first look to the saved value

**Steps.** On PostgreSQL, MySQL and SQL Server open a table with a UUID in bytes, cents, a currency, seconds and a status. Choose Date and time for the seconds with a right click on the column. Copy an amount, type another one, a time, a UUID, something that is none, and a word. Save, and look into the database with another program. Quit and open the table again.

**Expected.** All of it reads the way a person writes it, also while it waits. The mistake is refused where it was typed. The review reads like the cells, its SQL has the stored values, and exactly those are in the database. The chosen format is there again.

**Checked by.** `formatting` in `tools/measure.py`
