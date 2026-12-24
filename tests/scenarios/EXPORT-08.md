# EXPORT-08 What fails leaves no file

**Steps.** Export a statement that changes rows, one with a mistake, one that fails after thousands of rows, and an unknown form.

**Expected.** Each is refused with a reason. No file is left, and the database is unchanged.

**Checked by.** `tools/files.py`
