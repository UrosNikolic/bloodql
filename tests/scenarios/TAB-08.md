# TAB-08 Tables stay open beside each other, each as it was left

**Steps.** Open a table, filter and sort it and go to a row further down. Open another one with Ctrl and a click in the sidebar, then go back to the first. Click a table that has a tab, and one that has none. Open the same table twice.

**Expected.** Each tab has its filter, its order, its row and its place, and going back asks the database nothing. A click goes to the tab of a table, or opens it in the tab on screen. The same table twice is told apart by its filter.

**Checked by.** `app/tabbing_tests.blood`
