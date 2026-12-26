# READER-08 No two things on screen share an id

**Steps.** Open every page, every page of Settings and every window over the page, and compare the ids of all that a screen reader gets.

**Expected.** Each id is there once.

**Why it exists.** The title row of Settings once had the id of the row with the search on Shortcuts, and a screen reader was led to the wrong place for the cross.

**Checked by.** `tools/measure.py`
