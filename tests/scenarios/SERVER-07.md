# SERVER-07 Costly queries recorded with question marks

**Steps.** On PostgreSQL 9.4 to 9.6 with `pg_stat_statements` open Costly and ask for the plan of a query with left out values. Do it with one that has `?` as an operator on json, too.

**Expected.** Each left out value gets a field of its own, and an operator stays an operator. A query that has none is planned at once. Before version 12 the window says that PostgreSQL 12 and later can plan it without values.

**Why it exists.** Before version 10 the server writes `?` where newer ones write `$1`.

**Checked by.** `app/server_tests.blood`
