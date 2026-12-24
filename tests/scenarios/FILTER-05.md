# FILTER-05 saved filters stay in a file and read as a sentence

**Steps.** Save filters for several tables, with tabs and line ends in them, among lines that this version does not know. Read a saved filter as a sentence.

**Expected.** Everything comes back as it was, and unknown lines are kept.

**Checked by.** `app/habits.blood` and `app/where_tests.blood`
