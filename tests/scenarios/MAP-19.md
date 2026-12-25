# MAP-19 A search in the diagram finds tables and columns

**Steps.** Open a schema of several hundred tables. Type a part of a column name in the search over the list, then `table.column`, then the exact name of a table. Press Enter a few times. Zoom out until no name can be read. Clear the search.

**Expected.** Every table that fits is lit up, close by with the matching columns marked, and the others step back. The list shows the same tables, each with the column that fits. Enter goes from one to the next and round again. With 10,000 columns typing stays as quick as without.

**Checked by.** `app/map.blood`, `tools/measure.py`
