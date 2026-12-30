# DUCK-03 Schemas with several parts and types with their own names are written right

**Steps.** Use schemas with dots and quotes in their names, and columns of structs, unions, maps and enums.

**Expected.** Every name keeps its spelling and gets quotes only where DuckDB needs them. The script of a table has a line for each column.

**Checked by.** `app/objects_duck.blood`, on files in the lab folder.
