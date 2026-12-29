# SNOW-08 A large answer comes in pages

**Steps.** Against the pretend server run `select * from BIG` with the row limit above 8 and read to the end. Run it again with the row limit at 4 and stop there. Run `select id from ORDERS order by id`.

**Expected.** All 8 rows of `BIG` arrive once, in order, across three parts, and the count of parts says how many there are. With the limit at 4 only four rows show and the result says it is cut off. The 5 orders arrive across two parts.

**Why it exists.** Snowflake sends the first part with its answer and the next parts each by their own request, so a large answer has to be paged without losing or repeating a row.

**Checked by.** `app/snowflake_tests.blood`, against `tools/pretend_snowflake.py`.
