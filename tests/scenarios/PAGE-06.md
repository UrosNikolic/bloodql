# PAGE-06 Pages by mouse and keyboard

**Steps.** In a table of 100,000 rows press the four arrows below the rows, then Ctrl End, Ctrl Home, Alt PageDown and Alt PageUp. Click the row numbers, type 54,321 and press Return. Do it again with Escape. Change Rows of a table to Page by page in Settings and scroll to the end.

**Expected.** Each arrow and its keys do the same. The row that was typed is selected in the middle of the window. Escape changes nothing. An arrow that leads nowhere is faint and does nothing. Page by page, no rows come by themselves, and the line says which page it is.

**Checked by.** `going_through_pages` in `tools/measure.py`
