# FUZZ-01 Broken files and lying servers

**Steps.** Run `python3 tools/fuzz.py`. It changes good files and recorded answers of MySQL, MariaDB, SQL Server and ClickHouse in every way it can think of, and hands them to the engines with all checks of the compiler turned on.

**Expected.** No crash, no memory read or written past its end, nothing that takes longer than 20 seconds or more than 2.5 GB. What fails is kept in `build/fuzz/found` and belongs into `tests/broken` once it is fixed.

**Why it exists.** Reading by hand had missed three mistakes that this found within minutes.

**Checked by.** `tools/fuzz.py`
