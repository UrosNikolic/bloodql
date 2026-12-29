# SNOW-05 A statement that is stopped ends on the server as well

**Steps.** Against the pretend server run `select 'wait'` and watch it ask again until the answer arrives. Run `select 'cancel'`, which stays in progress, and press Stop. Then run `select 1`.

**Expected.** `select 'wait'` answers `waited` after one more check. `select 'cancel'` stops with the word Stopped and the pretend server gets the cancel call for its handle. The next statement runs in the same connection.

**Why it exists.** Leaving only the line would let Snowflake go on with a statement for nobody.

**Checked by.** `app/snowflake_tests.blood`, against `tools/pretend_snowflake.py`.
