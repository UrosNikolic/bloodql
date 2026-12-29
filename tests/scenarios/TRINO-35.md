# TRINO-35 The type of a nested column reads well in Structure

**Steps.** Open Structure of a table of Trino with a list of rows inside, and with field names that have capital letters or spaces.

**Expected.** The type stands on one line when the column says nothing else, and wraps when it is longer than the page. Only names that need quotes have them. Changing the type starts with the exact one, quotes included.

**Checked by.** `app/nested.blood`, and by hand in the window.
