# IMPORT-21 Damaged Excel and Parquet files

**Steps.** Import each file in `tests/broken/parquet` and `tests/broken/xlsx`. They claim more columns, rows, digits or bytes than there are, close what was never opened, or end in the middle.

**Expected.** Each is refused with a reason or shows what can be read. The app goes on and memory stays small.

**Why it exists.** Files come from other people. Each of these once read or wrote past its memory, or never came to an end.

**Checked by.** `tools/holes.py`
