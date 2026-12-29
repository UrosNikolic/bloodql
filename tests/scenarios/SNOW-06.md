# SNOW-06 Reading mode refuses a statement that changes anything

**Steps.** Turn read only on for a Snowflake connection. Try `insert into ORDERS (ID, CUSTOMER, TOTAL) values (9, 'ZED', 1.0)`, `create table X (ID int)`, `drop table ORDERS`, `put file:///tmp/a @stage`, `call do_something()`, a `with` procedure in dollar quotes followed by `call p()`, `select 1; delete from ORDERS` and `with x as (select 1) delete from ORDERS`. Count the rows of `ORDERS`, then run `use role analyst`, a `select`, a `with ... select`, `select replace('ab', 'a', 'c')` and `select 'delete; drop'`.

**Expected.** Every statement that does more than read is refused before it is sent, with a plain message that only reading is allowed here. That includes the `with` procedure and anything after a semicolon. `ORDERS` still has the same rows and the mock receives no request for a refusal. `use role` is accepted and reading still works, including `with ... select`, `replace()` and words that are only text in a string. An agent gets the same refusals.

**Why it exists.** Snowflake runs each statement auto-committed and has no read-only transaction, so the check before sending is the only guard.

**Checked by.** `app/snowflake_tests.blood`, against `tools/pretend_snowflake.py`.
