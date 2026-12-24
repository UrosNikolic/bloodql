# EXPORT-03 JSON keeps types

**Steps.** Export long numbers, yes and no, documents, lists inside lists, maps and tuples as JSON and JSON lines.

**Expected.** Numbers are numbers with every digit, lists are lists, documents are documents. What cannot be read as a list stays text.

**Why it exists.** Lists once came as text such as `{1,2}`.

**Checked by.** `tools/files.py`
