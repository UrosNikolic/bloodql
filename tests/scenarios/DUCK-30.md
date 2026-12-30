# DUCK-30 BloodQL and another program share a file

**Steps.** Ask a DuckDB file through an agent. Open the same file in another program, once for writing and once for reading, and ask again each time. Close it there and ask once more. Compare the file before and after.

**Expected.** The other program gets in a moment after the last answer. While it writes, the message names it with its process. Several programs read at the same time. Reading changes no byte of the file and leaves nothing beside it.

**Why it exists.** DuckDB keeps everybody out while one program writes, and most apps hold the file as long as they are open.

**Checked by.** `tools/duck_beside.py`
