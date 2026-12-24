# SWEEP-01 Only columns that could hold a value are read

**Steps.** Ask for words, numbers, dates and parts of a uuid against columns of many types, in every kind of database.

**Expected.** A number column is not read for a word, pictures are never read, and SQLite columns are read whatever their type says.

**Checked by.** `app/comb.blood`
