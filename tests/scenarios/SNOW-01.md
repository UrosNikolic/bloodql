# SNOW-01 A link and the form make the same Snowflake connection

**Steps.** Paste a link such as `snowflake://ana@127.0.0.1/SHOP/PUBLIC?warehouse=WH&role=ANALYST` against the pretend server, and one with a token as the userinfo secret, as in `snowflake://ana:<token>@127.0.0.1/SHOP/PUBLIC`, and one with `?token=`. Fill the form by hand with the same account, database and schema, with a token. Copy the link back. Try a link with no host and one without a user.

**Expected.** Both ways open the same database, schema, warehouse and role, and the form has a Token field and no Password choice. A token in the userinfo secret or behind `token=` is taken as the token. The copied link has no token in it. A link that lacks a host says what is missing before it connects, and a link without a user works with a token.

**Why it exists.** Snowflake has a warehouse and a role that other engines do not, and a link has to carry them both ways without a secret.

**Checked by.** `app/connection.blood` (SNOW-01) and `app/snowflake_tests.blood`, against `tools/pretend_snowflake.py`.
