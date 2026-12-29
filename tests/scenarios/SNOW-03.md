# SNOW-03 The sidebar lists schemas, tables, views and columns

**Steps.** Open a Snowflake connection to the pretend server. Look at the schemas, open `PUBLIC`, open the table `ORDERS` and the view `BIG_ORDERS`, and read the columns inside each. Open Structure on `ORDERS`.

**Expected.** `PUBLIC` is listed with its tables and views, and `INFORMATION_SCHEMA` is not shown. `ORDERS`, `CUSTOMERS` and `BIG` are tables and `BIG_ORDERS` is a view. Columns have their names, types and whether they allow null, such as `NUMBER(38,0)` and `TEXT(16777216)`. No sizes are shown.

**Why it exists.** Snowflake keeps its catalog in `information_schema` with its own type names, and names written without quotes come back in capitals.

**Checked by.** `app/snowflake_tests.blood`, against `tools/pretend_snowflake.py`.
