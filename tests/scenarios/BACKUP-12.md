# BACKUP-12 ClickHouse there and back

**Steps.** Back up a database on the server, find it in the list, bring it back under another name, and then under its own.

**Expected.** The rows are the same and views read the new tables. The name that exists is refused.

**Why it exists.** An answer once said that hundreds of thousands of statements failed, because bytes were taken for failures.

**Checked by.** `tools/backing.py`
