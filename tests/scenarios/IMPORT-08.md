# IMPORT-08 Large files come in without memory growing

**Steps.** Run `tools/arriving.py --large 10000000`, which exports ten million rows from each database and imports them again.

**Expected.** Every value comes back, and the program stays below 200 MB.

**Why it exists.** A file is never held in memory. Parquet needs the most, since it comes in groups of rows.

**Checked by.** `tools/arriving.py` with 250,000 rows as CSV and Parquet. `--large` runs the full size, which takes some minutes
