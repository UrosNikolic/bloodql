# PASTE-01 A block is read the way spreadsheets write it

**Steps.** Copy cells from LibreOffice, Excel and Google Sheets, some with a line break, a tab or quotes in them, and paste them into a table.

**Expected.** Every value arrives in its own cell. Quotes that belong to the text stay, those around a value go away, and the line break at the end is no row.

**Checked by.** `app/pasting.blood`, `tools/measure.py`
