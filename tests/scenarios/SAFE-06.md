# SAFE-06 Read only on ClickHouse

**Steps.** Send 23 kinds of writing to a read only session, such as stopping the queries of others and hiding that behind a comment.

**Expected.** Each is refused and nothing changes. Questions with comments or brackets in front still work.

**Checked by.** `app/clickhouse_tests.blood`
