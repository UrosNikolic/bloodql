# ALL-19 The disk fills up during an export

**Steps.** Write a result of 27 MB to a disk with 3 MB as CSV, JSON, Excel and Parquet.

**Expected.** Each says that the disk is full, and nothing half written stays behind.

**Checked by.** `disk_full` in `tools/measure.py`
