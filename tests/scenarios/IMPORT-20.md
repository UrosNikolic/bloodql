# IMPORT-20 Only the rows that clash stay out, and quickly

**Steps.** Import 30,000 rows, leaving out what does not fit, into a table with a primary key, a second unique column and a rule. Some rows repeat a key, some repeat the other column, some repeat both and some break the rule. In one stretch every other row is bad, and in others there is none for thousands of rows.

**Expected.** A row stays out when it clashes with one before it or breaks the rule, and every other row is in. The list names the right lines in the order of the file. It takes seconds on every database, SQL Server included.

**Why it exists.** SQL Server says which value clashed but not in which row. The search used to begin with small blocks after every bad row, so 100,000 rows with 1,000 repeated ones took a minute and a half.

**Checked by.** `tools/arriving.py`
