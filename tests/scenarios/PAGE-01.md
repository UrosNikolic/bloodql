# PAGE-01 large columns arrive short, and keys whole

**Steps.** Open a table with JSON, long text and binary columns over a slow connection. Scroll to the end, then press Load all.

**Expected.** The first 200 rows show quickly, more come before the end is reached, and no row is missing or there twice. Long values are cut in the table but whole when they are copied, opened or saved. A key is never cut.

**Checked by.** `app/paging.blood` for the statement, and the window by hand
