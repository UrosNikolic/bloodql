# IMPORT-07 Nothing comes in without a person

**Steps.** Let an agent import where it may only read, where the connection never changes, and where a person has to allow it. Import a file whose late rows are longer or emptier than the first hundred thousand, and one without a value the table needs.

**Expected.** The first two are refused, and the third waits for the person. The late rows fit. The missing value is named before anything is written.

**Checked by.** `tools/arriving.py`
