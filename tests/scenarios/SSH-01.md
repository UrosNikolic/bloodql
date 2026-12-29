# SSH-01 Databases behind SSH open

**Steps.** Open two sessions at once through an SSH server. Read 15,000 rows from Trino the same way, with encryption.

**Expected.** Both read their rows.

**Why it exists.** Many production databases can only be reached this way.

**Checked by.** `tools/private.py`
