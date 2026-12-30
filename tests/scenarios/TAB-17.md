# TAB-17 A tab shows unsaved work, keeps its page and can become a window

**Steps.** Change a value in one table, open another in a tab and choose Structure there. Go back and forth. Then pull a tab out of the bar.

**Expected.** The tab of the changed table has a ring until the change is saved. Rows and Structure stay as they were in each tab. The tab that was pulled out is a window with the same table, its filter and its place, and is gone from the first one.

**Checked by.** `table_tabs` in `tools/measure.py`
