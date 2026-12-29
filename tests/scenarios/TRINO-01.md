# TRINO-01 Rows, mistakes and changes come back as they are

**Steps.** On Trino, read a value of each kind, one of them the largest whole number. Run a statement with a wrong column and one with a typing mistake. In reading mode, try to make a table, also behind `explain analyze` and through `table(shop.system.query(…))`. Make a table, add rows and count a large one.

**Expected.** Every value arrives to the last digit. A mistake points at its place in the text. Reading mode refuses everything that could change something, and the table is not there afterwards. The number of changed rows is right.

**Why it exists.** Trino sends its answers in pieces over HTTP and has its own words for everything.

**Checked by.** `app/trino_tests.blood`, against the server `tr484` of the lab.
