# FILTER-13 the filter above the rows suggests as you type

**Steps.** Open a table and type `st` into the filter. Take the column with Tab, the comparison with Enter and a value with the arrows and Enter, then press Enter once more. Then do it with two conditions, with a value typed halfway, and with a click on a column whose name has a space.

**Expected.** Each step offers what fits. Enter goes on as long as the condition is unfinished, and shows the rows once it is whole. Names with a space get their quotes, and so do values.

**Why it exists.** People had to remember every column to filter a table.

**Checked by.** `tools/measure.py`
