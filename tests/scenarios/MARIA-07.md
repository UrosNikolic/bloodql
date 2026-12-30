# MARIA-07 A comparison knows sequences, packages, history and periods

**Steps.** Compare two databases that differ in a sequence, a package, the history of a table, a period, a vector index and a compressed column. Run the script, and compare again.

**Expected.** The second time nothing is different, and no row is lost.

**Why it exists.** A table with history refuses every change until it is told what happens to its old rows.

**Checked by.** `app/compare_tests.blood`, against the servers of the lab.
