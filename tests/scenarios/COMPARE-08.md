# COMPARE-08 A change that cannot work changes nothing

**Steps.** Apply a comparison that makes a column required while a row has nothing in it. Then press Open in editor.

**Expected.** The database's own words show above the differences, nothing changed, and the script opens in the editor with all of it selected.

**Why it exists.** A script that stops in the middle leaves a schema that matches nothing.

**Checked by.** `tools/measure.py`
