# FILTER-18 A filter that is typed and not applied says so

**Steps.** Open a table, type `id > 100` into the filter and press Escape twice, so the caret is back in the rows. Press Apply in the box. Change the text and click a row without pressing Return. Take the text out and look again. Do it in a small window.

**Expected.** Apply stands in the box as long as its text is not what the rows were filtered by, and it goes away when it is. Pressing it filters and leads to the rows. The text is never lost by Escape. Nothing in the header moves out of the window.

**Why it exists.** After Escape the text stayed in the box over rows that it had not filtered, so it looked as if every row matched.

**Checked by.** `tools/measure.py`
