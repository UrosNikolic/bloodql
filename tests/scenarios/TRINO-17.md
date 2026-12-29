# TRINO-17 A schema of Trino becomes the same as another one

**Steps.** Compare two schemas of an Iceberg catalog behind Trino. They differ in columns, types, notes, options and views, and a table is only in one of them. Run the script. Compare again.

**Expected.** The script names no place where files are and no catalog. Afterwards only what Trino cannot change is left, and the app says that it has to be done by hand.

**Why it exists.** The script Trino gives for a table says where its files are. A second table made from it would share them with the first, and deleting one would take the rows of both.

**Checked by.** `app/compare_tests.blood`, against the server `tr484` of the lab.
