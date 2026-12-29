# SNOW-09 Unquoted names fold to capitals, and use changes the context

**Steps.** Open a Snowflake connection to the pretend server with a lowercase database, schema, warehouse and role. Run `select current_database() || '.' || current_schema() || ' ' || current_warehouse() || ' ' || current_role()`. Run `use database SHOP`, `use schema PUBLIC`, `use schema DB.SCHEMA`, `use warehouse WH` and `use role ANALYST`, each followed by a reading statement, and try a `use` written without quotes. Then run `use database "shop"` and read `current_database()`. Read the request log of the pretend server.

**Expected.** Unquoted context names fold to capitals, so the connection reports `SHOP.PUBLIC WH ANALYST`. `use database`, `use schema`, `use warehouse` and `use role` change the context of the statements that follow, and `use schema DB.SCHEMA` changes both database and schema. A `use` written without quotes folds its name to capitals too, while a name in double quotes keeps its case. None of the `use` statements is sent to the server: they add nothing to the pretend server's request log. The pretend server keeps its rows in SQLite, which matches names without regard to case, so this scenario checks the context names the engine reports and sends, not identifier folding inside the server.

**Why it exists.** Snowflake folds unquoted names to capitals and keeps a session's database, schema, warehouse and role between statements.

**Checked by.** `app/snowflake_tests.blood`, against `tools/pretend_snowflake.py`.
