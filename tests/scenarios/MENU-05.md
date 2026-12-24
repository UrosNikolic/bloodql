# MENU-05 a long list of columns narrows while typing

**Steps.** Open the columns of a condition on a table with more than ten, type a part of a name, use Backspace, the arrows and Enter.

**Expected.** Names that begin with the word come first and those that contain it follow. Nothing found says so. The menu stays in its place.

**Checked by.** `tools/measure.py`, choosing_filters
