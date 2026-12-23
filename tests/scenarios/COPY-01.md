# COPY-01 Copied rows survive tabs, quotes and line breaks

**Steps.** Copy values that hold each of them.

**Expected.** They are quoted, so a spreadsheet reads them as one value.

**Why it exists.** One tab in a value would move every column after it.

**Checked by.** `app/grid.blood`
