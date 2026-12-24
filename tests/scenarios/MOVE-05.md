# MOVE-05 Copying a schema from its menu

**Steps.** Press the name of a schema with the right button and choose Copy to a database. Untick one table, and press Copy.

**Expected.** The sheet lists every table with its rows, and unticks what is there already. The card counts the tables, then says how many rows went and how long it took. The other database has all but the one that was unticked, with links and indexes.

**Checked by.** `bin/measure`
