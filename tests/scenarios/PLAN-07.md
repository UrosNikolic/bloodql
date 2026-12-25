# PLAN-07 From a file to real tables

**Steps.** Open a DBML file from the menu of the diagram, from Ctrl K and from the import sheet. Press Write the SQL, look at it, and run it. Do it on a connection of another kind than the plan. Close the plan.

**Expected.** Opening changes nothing in the database. The SQL is written for the database that is open and only runs when somebody runs it. The query has the name of the file. The new tables are in the diagram of the database.

**Checked by.** `tools/measure.py`
