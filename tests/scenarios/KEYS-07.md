# KEYS-07 Home and End stay in what somebody types

**Steps.** Edit a cell, press Home, type a letter, press End and type another. Do the same in the filter above the rows. Then select a cell without editing it and press both.

**Expected.** The caret goes to the start and to the end of the text, and the letters land there. Nothing is saved and the rows do not move. Without editing, the first and the last row are selected.

**Why it exists.** On the Data screen both keys left the cell, kept what was typed so far and went to the last row.

**Checked by.** `ends_of_a_field` in `tools/measure.py`
