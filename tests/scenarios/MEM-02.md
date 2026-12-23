# MEM-02 A million rows fit in little memory

**Steps.** Open a table of 1 million rows and 7 columns, all of them fetched, and scroll for nine seconds. The database itself is a file on disk.

**Expected.** 150 MB or less, graphics included (S4).

**Why it exists.** Memory must not grow with scrolling, and rows should cost little more than their text.

**Checked by.** `bin/measure`
