# COLUMN-02 Moving and hiding columns changes what is seen and nothing else

**Steps.** Hide the primary key, move other columns, then edit a value, load more rows, open a long value and refresh.

**Expected.** Every value stays under its own name. The row can still be edited although its key is hidden, rows that come later have the same order, and the chosen column stays chosen.

**Checked by.** `app/columns.blood`, `tools/measure.py`
