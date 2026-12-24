# BACKUP-13 SQLite there and back

**Steps.** Back up a file that is open elsewhere, delete rows, bring it back as a new file and then over the first one.

**Expected.** Both have every row. What was there before stays beside it with `.before` at its end.

**Checked by.** `tools/backing.py`
