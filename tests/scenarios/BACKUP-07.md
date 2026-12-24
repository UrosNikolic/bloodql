# BACKUP-07 PostgreSQL there and back

**Steps.** Back up a database with odd names, bytes, JSON, lists, an enum, a view, a function, an index and an owner of its own, compressed and as SQL. Bring both back.

**Expected.** Every value, the function, the index and the owner are the same. The file can be read by its owner only.

**Checked by.** `tools/backing.py`
