# EDIT-19 The review names rows the way people do

**Steps.** Open a table whose key is a long made-up id, such as any table of Convex or one with a UUID, and with a column like `name`, `title` or `email`. Change values in three rows, delete a fourth, and open the review. Then change a row of a second table as well. Hide the naming column as personal data, change a row and look once more. Do the same on a table with a short numeric key.

**Expected.** Each row stands there with its name, such as `Ana Moreau`, and never with an id that is cut off. With all rows from one table the table is named once above them, and with several tables every line names its own. A hidden name never shows, and the next naming column or the key takes its place. A short key stays as it is, such as `id 42`. What is sent still finds the row by its key.

**Checked by.** `app/edits.blood`, `app/keeping.blood`, `tools/measure.py` (ROWS-10), by hand for the hidden column
