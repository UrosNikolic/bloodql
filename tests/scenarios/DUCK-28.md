# DUCK-28 What DuckDB refuses is said in words a person can use

**Steps.** Delete a row others link to, change its list, add a row that links to nothing, repeat a key, and call a function of an extension that is not there.

**Expected.** Each time the reason names the row or the extension, without sending anybody to the manual.

**Why it exists.** DuckDB refuses to change a list in a row others link to and only says that a link is violated.

**Checked by.** `app/duck_hand_tests.blood`, on files in the lab folder.
