# COPY-04 Copying selected cells from the window

**Steps.** Select a few cells with Shift and the arrow keys, open the menu with the right button and choose each form. With one cell selected choose Copy row as. Paste the SQL insert into an empty copy of the table.

**Expected.** The clipboard has just those cells, and a line says how many rows were copied and how. The pasted insert runs and gives the same rows.

**Checked by.** `tools/measure.py`, check `copy_forms`
