# NOTE-01 what is refused is said in front of the page

**Steps.** On a read only connection open the structure of a table and press Add column.

**Expected.** A message near the lower edge says that the connection is read only. Nothing on the page moves, and the message leaves by itself.

**Why it exists.** It used to be a red line above the columns, which pushed the whole page down.

**Checked by.** `tools/measure.py`
