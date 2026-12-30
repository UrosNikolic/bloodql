# ROWS-17 The list of tables shows how many rows there are once the last one is here

**Steps.** On MySQL or MariaDB, make a table, add a few rows and open it at once. Filter it, take the filter away, and open a table with more rows than one page.

**Expected.** The number beside the table is the one under its rows as soon as the last row is here. With a filter, or while there are more rows, the estimate of the database stays. A view has no number.

**Why it exists.** MariaDB counts a table again only after many changes. A new table with one row stood in the list with 0.

**Checked by.** `app/pages_tests.blood`
