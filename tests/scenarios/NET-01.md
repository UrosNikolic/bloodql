# NET-01 Every server is reached through each kind of proxy, by a name only the proxy knows

**Steps.** Connect to PostgreSQL, MySQL, ClickHouse and Trino through a SOCKS5 and an HTTP proxy, with and without a user, to a host that only the proxy can find. Read 15 MB over two sessions at once.

**Expected.** Every query answers the same as without a proxy. A wrong password says so.

**Checked by.** `app/ways_tests.blood` through `tools/private.py ways`
