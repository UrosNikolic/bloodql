# MAP-33 Rules for deletes and changes come from the database

**Steps.** In PostgreSQL, MySQL and SQLite, make a foreign key with every pair of rules each of them knows. Ask for the diagram as DBML.

**Expected.** Every link says exactly what was written, with restrict and no action apart.

**Checked by.** `tools/linking.py`
