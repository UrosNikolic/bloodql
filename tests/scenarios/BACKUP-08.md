# BACKUP-08 Onto a server without its owners

**Steps.** Bring a PostgreSQL backup back on a newer server that lacks one of its roles.

**Expected.** Owners and rights are left out, and nothing fails.

**Why it exists.** `pg_restore` refuses servers newer than itself, and an owner that is missing fails one statement for every table.

**Checked by.** `tools/backing.py`
