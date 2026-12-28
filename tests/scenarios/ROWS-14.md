# ROWS-14 A new row starts at the first column a person fills in

**Steps.** Stand in any column of a table with a numbered id, add a row and type at once. Do the same in a table whose key is a text, and in one that has nothing but its id. Duplicate a row while standing in the last column

**Expected.** The text goes into the first column after the numbered id, into the key when it is a text, and into the id when there is nothing else. The copy stays in the column where the original was

**Why it exists.** The new row started wherever somebody stood before, often at its end or on an id that the database numbers itself.

**Checked by.** `ROWS-14` in `app/newrow_tests.blood`, ROWS-07 in `tools/measure.py`
