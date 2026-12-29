# SNOW-02 A token signs in, and a wrong one is refused

**Steps.** Connect to the pretend server with the right token, a wrong token and none. Try a token over a plain connection to a host that is not local. Point a connection at an address that is not Snowflake.

**Expected.** The right token opens, and the connection reports its account and user. A wrong token says Snowflake refused the token. Without one the app says where to type it. A token over plain HTTP to a remote host is refused before anything is sent. A wrong address says the server did not answer the way Snowflake does.

**Why it exists.** Sign-in is the commonest failure, and a token must never go over a plain line.

**Checked by.** `app/snowflake_tests.blood`, against `tools/pretend_snowflake.py`.
