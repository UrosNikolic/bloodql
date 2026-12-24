# COLUMN-05 Rows are sorted by several columns

**Steps.** Click a header, then click others with Shift. Click one of them again with Shift. Do the same with the answer of a query. Click a header without Shift.

**Expected.** Arrows carry the place of each column, starting with 1. Later columns only count among rows that are equal in the ones before. A second Shift click turns one around and a third takes it out. A plain click sorts by that column alone. In a table the database sorts, in an answer the app does.

**Checked by.** `app/results.blood`, `tools/measure.py`
