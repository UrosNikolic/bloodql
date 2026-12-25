# BEGIN-01 SQL runs in every session before anything else

**Steps.** Give a connection something to run after connecting, such as a role or a search path, on PostgreSQL, MySQL and ClickHouse, for a connection that only reads and for one that may change. End the session on the server.

**Expected.** It holds for every statement, and again after the connection came back.

**Why it exists.** A role or a time zone that is only there sometimes is worse than none.

**Checked by.** `app/begin_tests.blood`
