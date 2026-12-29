# TRINO-21 A row inside of a value goes back in the order of its type

**Steps.** Take a list of rows with maps and rows inside, whose names have spaces and capital letters. Write its fields in another order, leave one out, add one that does not exist. Do the same with a row without names and one that has a name twice.

**Expected.** Every value lands in its place, and what is left out becomes empty. A field that does not exist makes Trino refuse the value. Rows without names stay lists.

**Checked by.** `app/nested.blood`.
