# MSSQL-07 SQL Server diagrams

**Steps.** Script a two-column key and a foreign key with a different order from the table. Give the identity a seed and increment. Read a PostgreSQL identity with START WITH as well.

**Expected.** Keep both key orders, the identity options and the delete action in the script. Keep the PostgreSQL dialect when it specifies a starting value.

**Checked by.** `app/sqlserver_catalog_tests.blood`
