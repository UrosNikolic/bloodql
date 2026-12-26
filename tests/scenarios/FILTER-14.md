# FILTER-14 suggestions in the filter never get in the way

**Steps.** Type `id > 150` without looking at the list and press Enter. Press Ctrl Space in an empty filter, then Escape, and type on. Leave the list open for a few seconds, then click a row.

**Expected.** The filter is used as it was typed. Ctrl Space shows every column, Escape closes only the list and typing goes on. The list stays while the app looks for new rows by itself, and goes with a click somewhere else.

**Why it exists.** The look for new rows every two seconds closed the list, and tips as well.

**Checked by.** `tools/measure.py`
