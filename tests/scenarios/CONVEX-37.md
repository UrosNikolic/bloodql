# CONVEX-37 A new document shows after it was saved

**Steps.** Open a table of Convex with more documents than fit, without a filter and unsorted. Add a row, fill in what is needed and save. Then add one while the table is sorted, and one while a filter is on.

**Expected.** The first time the list goes to its top, where the new document is and is chosen. Sorted or filtered, the list stays where it was, since nobody can say where the document went. The review lists what is saved, and the count goes up.

**Checked by.** `tools/convex_window.py`
