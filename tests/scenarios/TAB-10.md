# TAB-10 A table that waits is read again after something was written

**Steps.** Leave a table in a tab, change a row of it elsewhere and go back. Then save an edit or run a query that writes, and go back again.

**Expected.** Rows show at once as they were as long as nothing was written here, and are read again after a save or a query that writes. The row somebody was at stays chosen.

**Checked by.** `app/tabbing_tests.blood`
