# MAP-42 What changed since a day

**Steps.** Show the diagram. Change the schema, from here or elsewhere, and show it again days later. Choose Compare and a day under Since, then Show in the diagram.

**Expected.** Each version is remembered once, up to sixty of them, without asking the database for more than the diagram needs. The version of now is not offered. What is new, changed and gone since that day is listed and marked. No version means no such row.

**Checked by.** `app/earlier.blood` and `comparing_in_the_diagram` in `tools/measure.py`
