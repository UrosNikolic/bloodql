# GUARD-17 A row with a hidden key is not edited by its dots

**Steps.**

1. Hide personal data on a Convex connection and open a table with several hundred documents.
2. Look through the ids.
3. Hide personal data on another database, and open a table whose key is an e-mail address.
4. Edit a value of one row, set it to null, delete the row, paste over several rows.
5. Show personal data and do the same.

**Expected.** No id of Convex is hidden. A row whose key is hidden says that personal data has to be shown first, with a button that shows it, and nothing is marked, neither here nor in another row. With personal data shown it is edited like any other.

**Why it exists.** One id in a few hundred adds up like the number of a bank account, so it was hidden, and an edit of such a row marked every row that looked the same.

**Checked by.** `app/hiding_tests.blood`, `tools/convex.py` and by hand
