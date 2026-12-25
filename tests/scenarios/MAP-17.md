# MAP-17 A key of two columns is joined on both of them

**Steps.** In a schema where a foreign key has two columns, ask for the way between its tables, in the diagram, from the assistant and from an agent. Type `join` in a query and take the condition that is offered. Copy the diagram as SQL. Do it on Postgres, MySQL and SQLite.

**Expected.** Every join compares both columns. The copied script has the key once, with both columns in it.

**Why it exists.** Each column was a link of its own, so a join compared only the first one and gave rows that do not belong together.

**Checked by.** `app/asking_tests.blood`, `app/catalog_tests.blood`, `tools/measure.py`
