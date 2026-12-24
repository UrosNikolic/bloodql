# BACKUP-01 Each database is backed up in its own way

**Steps.** Plan a backup of each kind of database, as a whole and in part.

**Expected.** PostgreSQL uses `pg_dump`, MySQL `mysqldump`, SQLite a copy of its own, and ClickHouse a statement on its server. No password is among the arguments.

**Checked by.** `app/backup.blood`
