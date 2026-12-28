# MOVE-09 Tables are not offered a copy onto themselves

**Steps.** With one connection only, to a database without schemas such as SQLite or Convex, choose Copy tables. Then add a second connection and choose it again. Do it on PostgreSQL with two schemas too.

**Expected.** Without another place a message says that there is no other database yet, with a button that adds one. With a second connection that one is chosen, and the list of targets leaves out the database the tables are in. On PostgreSQL the same connection stays in the list, since the tables can go to another schema.

**Why it exists.** The window opened with the same database on both sides and an empty table ticked, and only refused at the end.

**Checked by.** `tools/convex_window.py`
