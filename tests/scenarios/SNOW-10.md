# SNOW-10 Parts of Snowflake that are not built yet are refused

**Steps.** Open a Snowflake connection to the pretend server. Open the Server page, choose New table, choose Import a file, open Explain on a query, and try to change a row or a column. Read the refusal of each and watch the pretend server's request log.

**Expected.** Each refusal says what will not happen here yet and points to a Snowflake worksheet where that applies. The Server page says `Snowflake does not show its server here yet. Its own pages show that.` New table says `Snowflake tables cannot be created here yet. A Snowflake worksheet can do it.` Import a file says `Snowflake tables cannot take rows here yet. A Snowflake worksheet can load them.` Changing a table or column says `Snowflake tables cannot be changed here yet. A Snowflake worksheet can do it.` Changing a row says `Snowflake can be read here for now. Changing rows and tables comes in the next part.` Explain says `Snowflake writes its query plans as text lines, which BloodQL cannot show as steps yet.` Nothing is sent to the server for any of them. Reading rows, filtering, the diagram and copying rows out still work.

**Why it exists.** Snowflake has its own pages for these and runs each statement on its own, so a half-built surface must refuse rather than send SQL it was never written for.

**Checked by.** `app/snowflake_tests.blood`, against `tools/pretend_snowflake.py`.
