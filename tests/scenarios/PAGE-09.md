# PAGE-09 A table of Trino has every row once, though its rows come in another order every time

**Steps.** Make a table of 1,050 rows in an Iceberg catalog, written in seven goes, with ten rows that are there twice. Open it without a sort. Go through all of it by scrolling, with Load all, and with the button for the next page. Sort it by a column that has the same value in many rows. Go to the next pages, the last one, back to the first, and to a row somebody typed.

**Expected.** Every row is there exactly as often as the table has it, and the rows that were shown first stay where they are. With a sort every page has the rows that belong on it.

**Why it exists.** Trino reads many files at once and has no keys. Four pages asked for one after another had up to 18 of 100 rows twice, and others were missing.

**Checked by.** `app/pages_tests.blood`, against the server `tr484` of the lab.
