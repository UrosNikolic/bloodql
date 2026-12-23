# FILTER-02 A broken filter can be fixed

**Steps.** Enter a filter that tries to add a second statement, then correct it.

**Expected.** The error shows in place of the rows, nothing runs, and the filter stays to be corrected.

**Why it exists.** The error once hid the filter. SQLite also ran the first statement and silently skipped the rest.

**Checked by.** `bin/measure`
