# SERVER-01 The costliest statements are counted right on every server

**Steps.** On PostgreSQL 14 and 19, MySQL 8 and 9, and ClickHouse 24 and 26, note the numbers, run one new statement seven times with different values, and look again.

**Expected.** The statement is there once, with exactly seven runs, its rows, and what the server had to read. The time since the first look only holds those seven. Its plan can be asked for as it was recorded, also on PostgreSQL where the values are gone.

**Checked by.** `app/server_tests.blood`
