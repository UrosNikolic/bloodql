# EDIT-22 Names of tables and functions stand out

**Steps.** Write a query that joins two tables with aliases and calls a function. Then use `extract(year from at)`, `is distinct from`, a second table after a comma, a query in brackets with a name, and a comment that ends with `from`. Look at it in several themes, and at the code of a board.

**Expected.** Function names, table names and aliases each have a colour, different from columns and keywords. Only words that really name a table, or stand for one, have the colour of tables. Text in quotes and comments keeps its own colour, and so does the code of a board.

**Checked by.** `app/check.blood`
