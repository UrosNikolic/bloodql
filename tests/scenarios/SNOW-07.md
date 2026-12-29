# SNOW-07 A mistake points at its place in the statement

**Steps.** Against the pretend server run `select * from MISSING_TABLE`, then `select * from ORDERS where`, then `select nope from ORDERS`. Read each message and where the editor marks it. Log in with a wrong token.

**Expected.** Each answer begins with `SQL compilation error` and names line 1 and a position, such as position 14 in the message and 15 in the editor for `MISSING_TABLE` and the end of the statement for a missing condition. The editor marks that place. A wrong token says Snowflake refused the token, in plain words.

**Why it exists.** Snowflake puts the line and position inside the message text instead of fields of their own, and counts the position from 0 while the editor counts from 1.

**Checked by.** `app/snowflake_tests.blood`, against `tools/pretend_snowflake.py`.
