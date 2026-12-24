# EXPORT-05 Excel opens the file with the right types

**Steps.** Read an exported Excel file.

**Expected.** Dates are dates, and times keep their microseconds. A number longer than 15 digits stays text, since Excel would round it. A text such as `=1+1` stays text and is no formula.

**Checked by.** `tools/files.py`
