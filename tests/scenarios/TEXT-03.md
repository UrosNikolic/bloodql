# TEXT-03 Close and roomy rows

**Steps.** On the page Text and size choose Close, Usual and Roomy for the rows of a table. For each, scroll a large table to its end, press Page Down, click a row, edit a cell, open the choice of a foreign key, select by dragging, and look at the empty places while rows load.

**Expected.** The rows have the height at once and the row that was clicked is the one that is selected. The last row ends at the bottom. The field and the choice lie exactly on their cell. Lists that are no data keep their height.

**Checked by.** `app/scroll.blood`, `tools/measure.py`
