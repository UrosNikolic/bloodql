# WINDOW-08 Tabs keep their connection when they move

**Steps.** Make a temporary table in a tab, move the tab to a new window and read the table there. Close the first window.

**Expected.** The table is there, because the connection moved along. The next window takes over the files of the first.

**Checked by.** `app/windows_tests.blood`
