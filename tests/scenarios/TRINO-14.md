# TRINO-14 A file goes into a table of Trino whole or not at all

**Steps.** Import a file with 30,000 rows into a new table on Iceberg and into one on the memory catalog. Import a file with rows that do not fit, once refusing them and once leaving them out. Import rows that are there already, once leaving them alone and once updating them.

**Expected.** Every row and every value is there. The window offers no key for the new table, because Trino has none. A refused file leaves the table as it was. Rows that do not fit are listed with their line. No helping table is left behind.

**Why it exists.** Trino keeps every statement for good, so rows of a large file wait in a table of their own and go over in one statement.

**Checked by.** `app/trino_tests.blood`, against the server `tr484` of the lab.
