# COPY-06 Copied updates give the same rows elsewhere

**Steps.** Select rows, choose Copy as SQL update and run the text in another copy of the table. Try it with only the key selected, and in ClickHouse.

**Expected.** Both tables are the same afterwards. With only the key it says what to select, and ClickHouse does not offer it.

**Checked by.** `tools/measure.py`
